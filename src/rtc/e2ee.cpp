#include "onesay/rtc/e2ee.hpp"

#include <algorithm>
#include <condition_variable>
#include <exception>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <variant>

#include "onesay/control/crypto.hpp"
#include "onesay/control/json.hpp"

namespace onesay::rtc {

namespace {

bool parse_digits(std::string_view s, std::size_t pos, std::size_t count, int& out) noexcept {
  if (pos + count > s.size()) return false;
  int val = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const char ch = s[pos + i];
    if (ch < '0' || ch > '9') return false;
    val = val * 10 + (ch - '0');
  }
  out = val;
  return true;
}

bool is_leap_year(int year) noexcept {
  return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int days_in_month(int year, int month) noexcept {
  static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month < 1 || month > 12) return 0;
  if (month == 2 && is_leap_year(year)) return 29;
  return kDays[month - 1];
}

std::int64_t days_from_civil(int year, unsigned month, unsigned day) noexcept {
  year -= month <= 2u ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153u * (month + (month > 2u ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + day - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return static_cast<std::int64_t>(era) * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

// Legacy (protocol 5/6) epoch length; used only to check the server's own epoch arithmetic.
constexpr std::int64_t kLegacyEpochMs = 30000;
constexpr std::int64_t kMaxSafeInteger = 9007199254740991LL;
constexpr const char* kInvalidResponse = "RTC media key response is invalid.";

control::OneSayError media_key_error(std::string message) {
  return control::OneSayError(
      control::generated::ErrorCode::ResourceStateInvalid,
      "resource_state_invalid",
      0,
      "sdk.rtc_encryption",
      std::move(message),
      {},
      std::nullopt,
      std::nullopt,
      false);
}

constexpr const char* kSinkInstallRefused = "LiveKit did not install the RTC media key.";
constexpr const char* kSinkActivationRefused = "LiveKit did not activate the RTC sender key index.";

// Runs one call into the application's MediaKeySink. A OneSayError from the sink keeps its own
// type and retryability; any other exception (for example from upstream LiveKit) becomes a
// non-retryable sdk.rtc_encryption error with a fixed message, so no key bytes reach it.
template <typename Call>
void call_sink(Call&& call, const char* refusal) {
  try {
    call();
  } catch (const control::OneSayError&) {
    throw;
  } catch (...) {
    throw media_key_error(refusal);
  }
}

// LiveKit participant identity issued by OneSay for an E2EE connection.
bool is_native_identity(std::string_view value) noexcept {
  if (value.size() != 32u) return false;
  for (const char ch : value) {
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  return true;
}

std::int64_t floor_div(std::int64_t a, std::int64_t b) noexcept {
  std::int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
  return q;
}

struct ScopedResourceKeysZeroizer {
  control::generated::RTCMediaKeysResource& res;
  ~ScopedResourceKeysZeroizer() {
    if (res.sender.has_value()) {
      if (res.sender->keys.has_value()) {
        for (auto& k : *res.sender->keys) {
          control::secure_zeroize(k.key);
        }
      }
      if (res.sender->current_key.has_value()) {
        control::secure_zeroize(res.sender->current_key->key);
      }
    }
    for (auto& recv : res.receivers) {
      if (recv.keys.has_value()) {
        for (auto& k : *recv.keys) {
          control::secure_zeroize(k.key);
        }
      }
      if (recv.current_key.has_value()) {
        control::secure_zeroize(recv.current_key->key);
      }
    }
  }
};

// One key to install: ordinal is the key generation (generation model) or the legacy epoch.
struct PlannedKey {
  std::string identity{};
  std::int64_t ordinal{0};
  int key_index{0};
  std::vector<std::uint8_t> material{};
};

struct PlannedKeysZeroizer {
  std::vector<PlannedKey>& keys;
  ~PlannedKeysZeroizer() {
    for (auto& key : keys) control::secure_zeroize(key.material);
  }
};

// Standard Base64 of exactly 44 characters decoding to exactly 32 bytes.
std::optional<std::vector<std::uint8_t>> decode_media_key(const std::string& encoded) {
  if (encoded.size() != 44u) return std::nullopt;
  auto decoded = control::base64_decode(encoded, false);
  if (!decoded.has_value()) return std::nullopt;
  if (decoded->size() != kE2eeMediaKeyByteLength) {
    control::secure_zeroize(*decoded);
    return std::nullopt;
  }
  return decoded;
}

// The caller reserves capacity so push_back never reallocates or throws after decoding.
void plan_generation(
    const std::string& identity,
    const std::optional<control::generated::RTCMediaKeyGeneration>& current_key,
    std::vector<PlannedKey>& out) {
  if (!is_native_identity(identity) || !current_key.has_value()) {
    throw media_key_error(kInvalidResponse);
  }
  const auto& key = *current_key;
  if (key.key_generation < 0 || key.key_generation > kMaxSafeInteger
      || key.key_index != static_cast<std::int32_t>(key.key_generation % kE2eeKeyringSize)) {
    throw media_key_error(kInvalidResponse);
  }
  auto material = decode_media_key(key.key);
  if (!material.has_value()) {
    throw media_key_error(kInvalidResponse);
  }
  out.push_back(PlannedKey{identity, key.key_generation, key.key_index, std::move(*material)});
}

void plan_legacy(
    const std::string& identity,
    const std::optional<std::vector<control::generated::RTCMediaKeyEntry>>& keys,
    std::int64_t issued_ms,
    std::int64_t valid_until_ms,
    std::vector<PlannedKey>& out,
    std::vector<std::size_t>& slots) {
  if (!is_native_identity(identity) || !keys.has_value() || keys->empty() || keys->size() > 2u) {
    throw media_key_error(kInvalidResponse);
  }
  const std::int64_t current = floor_div(issued_ms, kLegacyEpochMs);
  for (std::size_t position = 0; position < keys->size(); ++position) {
    const auto& entry = (*keys)[position];
    if (entry.epoch != current + static_cast<std::int64_t>(position)
        || entry.key_index != static_cast<std::int32_t>(entry.epoch % kE2eeKeyringSize)) {
      throw media_key_error(kInvalidResponse);
    }
    const std::int64_t starts_ms = entry.epoch * kLegacyEpochMs;
    const auto starts_at = parse_iso8601_unix_ms(entry.starts_at);
    const auto ends_at = parse_iso8601_unix_ms(entry.ends_at);
    if (!starts_at.has_value() || *starts_at != starts_ms
        || !ends_at.has_value() || *ends_at != starts_ms + kLegacyEpochMs
        || starts_ms >= valid_until_ms) {
      throw media_key_error(kInvalidResponse);
    }
    auto material = decode_media_key(entry.key);
    if (!material.has_value()) {
      throw media_key_error(kInvalidResponse);
    }
    out.push_back(PlannedKey{identity, entry.epoch, entry.key_index, std::move(*material)});
    slots.push_back(out.size() - 1u);
  }
}

struct RotationNotice {
  std::string publisher_identity{};
  std::int64_t key_generation{0};
};

// Collects the decoded member names of a flat top-level JSON object that control::parse_json
// already accepted, so duplicate names (which the parsed map collapses) can be refused.
// Refuses nested objects and arrays: every notice member is a scalar.
bool collect_top_level_names(std::string_view json, std::vector<std::string>& names) {
  int depth = 0;
  bool expect_name = false;
  std::size_t i = 0;
  while (i < json.size()) {
    const char ch = json[i];
    if (ch == '"') {
      std::size_t end = i + 1u;
      while (end < json.size() && json[end] != '"') {
        end += json[end] == '\\' ? 2u : 1u;
      }
      if (end >= json.size()) return false;
      if (depth == 1 && expect_name) {
        const auto decoded = control::parse_json(json.substr(i, end - i + 1u));
        const auto* name = std::get_if<std::string>(&decoded.value);
        if (name == nullptr) return false;
        names.push_back(*name);
        expect_name = false;
      }
      i = end + 1u;
      continue;
    }
    if (ch == '{' || ch == '[') {
      if (++depth > 1) return false;
      expect_name = ch == '{';
    } else if (ch == '}' || ch == ']') {
      --depth;
    } else if (ch == ',' && depth == 1) {
      expect_name = true;
    }
    ++i;
  }
  return true;
}

// {"v":1,"room_id":...,"publisher_identity":...,"key_generation":...,"reason":...} and nothing else.
std::optional<RotationNotice> parse_rotation_notice(
    const std::uint8_t* payload,
    std::size_t size,
    const std::string& expected_room_id) {
  if (payload == nullptr || size == 0u || size > kMediaKeyMaxRotationNoticeBytes) return std::nullopt;
  const std::string_view text(reinterpret_cast<const char*>(payload), size);
  try {
    const auto parsed = control::parse_json(text);
    const auto* box = std::get_if<control::generated::JsonObjectBox>(&parsed.value);
    if (box == nullptr) return std::nullopt;
    std::vector<std::string> names;
    if (!collect_top_level_names(text, names) || names.size() != 5u) return std::nullopt;
    const auto& object = box->get();
    if (object.size() != 5u) return std::nullopt;
    for (const char* name : {"v", "room_id", "publisher_identity", "key_generation", "reason"}) {
      if (object.find(name) == object.end()) return std::nullopt;
    }
    const auto* version = std::get_if<std::int64_t>(&object.at("v").value);
    const auto* room_id = std::get_if<std::string>(&object.at("room_id").value);
    const auto* publisher = std::get_if<std::string>(&object.at("publisher_identity").value);
    const auto* generation = std::get_if<std::int64_t>(&object.at("key_generation").value);
    const auto* reason = std::get_if<std::string>(&object.at("reason").value);
    if (version == nullptr || *version != 1
        || room_id == nullptr || *room_id != expected_room_id
        || publisher == nullptr || !is_native_identity(*publisher)
        || generation == nullptr || *generation < 0 || *generation > kMaxSafeInteger
        || reason == nullptr
        || (*reason != "member_revoked" && *reason != "permission_downgraded" && *reason != "publisher_joined")) {
      return std::nullopt;
    }
    return RotationNotice{*publisher, *generation};
  } catch (...) {
    return std::nullopt;
  }
}

bool is_non_retryable(const std::exception_ptr& error) {
  try {
    std::rethrow_exception(error);
  } catch (const control::OneSayError& err) {
    return !err.retryable();
  } catch (...) {
    return false;
  }
}

control::OneSayError to_reported_error(const std::exception_ptr& error) {
  try {
    std::rethrow_exception(error);
  } catch (const control::OneSayError& err) {
    return err;
  } catch (...) {
    return media_key_error("RTC media keys could not be refreshed.");
  }
}

struct OneShotGate {
  std::mutex mu;
  std::condition_variable cv;
  bool cancelled{false};
};

// Default MediaKeyDeferFn: runs task once on its own thread after the delay; never repeats.
std::function<void()> default_defer(std::chrono::milliseconds wait, std::function<void()> task) {
  auto gate = std::make_shared<OneShotGate>();
  std::thread([gate, wait, task = std::move(task)]() mutable {
    {
      std::unique_lock<std::mutex> lock(gate->mu);
      if (wait.count() > 0) {
        gate->cv.wait_for(lock, wait, [&gate]() { return gate->cancelled; });
      }
      if (gate->cancelled) return;
    }
    try {
      task();
    } catch (...) {
    }
  }).detach();
  return [gate]() {
    {
      std::lock_guard<std::mutex> lock(gate->mu);
      gate->cancelled = true;
    }
    gate->cv.notify_all();
  };
}

thread_local const void* tls_running_controller = nullptr;

} // namespace

std::optional<std::int64_t> parse_iso8601_unix_ms(std::string_view raw) noexcept {
  // Expected: YYYY-MM-DDTHH:MM:SS[.fraction](Z|+HH:MM|-HH:MM)
  if (raw.size() < 20u) return std::nullopt;
  if (raw[4] != '-' || raw[7] != '-' || (raw[10] != 'T' && raw[10] != 't')
      || raw[13] != ':' || raw[16] != ':') {
    return std::nullopt;
  }
  int year = 0;
  int month = 0;
  int day = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  if (!parse_digits(raw, 0u, 4u, year)
      || !parse_digits(raw, 5u, 2u, month)
      || !parse_digits(raw, 8u, 2u, day)
      || !parse_digits(raw, 11u, 2u, hour)
      || !parse_digits(raw, 14u, 2u, minute)
      || !parse_digits(raw, 17u, 2u, second)) {
    return std::nullopt;
  }
  if (month < 1 || month > 12 || day < 1 || day > days_in_month(year, month)
      || hour > 23 || minute > 59 || second > 60) {
    return std::nullopt;
  }

  std::size_t pos = 19u;
  int millis = 0;
  if (pos < raw.size() && raw[pos] == '.') {
    ++pos;
    const std::size_t frac_start = pos;
    int scale = 100;
    while (pos < raw.size() && raw[pos] >= '0' && raw[pos] <= '9') {
      if (scale > 0) {
        millis += (raw[pos] - '0') * scale;
        scale /= 10;
      }
      ++pos;
    }
    if (pos == frac_start) return std::nullopt;
  }

  if (pos >= raw.size()) return std::nullopt;
  std::int64_t tz_offset_secs = 0;
  if (raw[pos] == 'Z' || raw[pos] == 'z') {
    if (pos + 1u != raw.size()) return std::nullopt;
  } else if (raw[pos] == '+' || raw[pos] == '-') {
    const int sign = raw[pos] == '+' ? 1 : -1;
    if (pos + 6u != raw.size() || raw[pos + 3u] != ':') return std::nullopt;
    int tz_h = 0;
    int tz_m = 0;
    if (!parse_digits(raw, pos + 1u, 2u, tz_h) || !parse_digits(raw, pos + 4u, 2u, tz_m)) {
      return std::nullopt;
    }
    if (tz_h > 23 || tz_m > 59) return std::nullopt;
    tz_offset_secs = static_cast<std::int64_t>(sign) * (static_cast<std::int64_t>(tz_h) * 3600LL + static_cast<std::int64_t>(tz_m) * 60LL);
  } else {
    return std::nullopt;
  }

  const std::int64_t days = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
  const std::int64_t secs = days * 86400LL
                          + static_cast<std::int64_t>(hour) * 3600LL
                          + static_cast<std::int64_t>(minute) * 60LL
                          + static_cast<std::int64_t>(second)
                          - tz_offset_secs;
  return secs * 1000LL + static_cast<std::int64_t>(millis);
}

bool is_media_key_rotation_packet(
    bool has_sender_participant,
    bool reliable,
    std::string_view topic,
    std::size_t payload_size) noexcept {
  return !has_sender_participant && reliable && topic == kMediaKeyRotationTopic
      && payload_size > 0u && payload_size <= kMediaKeyMaxRotationNoticeBytes;
}

class MediaKeyController::Impl : public std::enable_shared_from_this<MediaKeyController::Impl> {
 public:
  explicit Impl(MediaKeyControllerConfig config);

  void refresh();
  void on_rotation_notice(const std::uint8_t* payload, std::size_t size);
  void on_track_subscribed(std::string_view publisher_identity);
  void on_reconnected();
  void on_local_track_published();
  void schedule_self_heal();
  void dispose() noexcept;
  void wait_for_running_tasks();
  std::optional<int> active_sender_key_index() const;

 private:
  enum class Trigger { kNotice, kReconnected, kSelfHeal, kRetry };

  struct NoticeTarget {
    std::string identity{};
    std::int64_t key_generation{0};
  };

  struct Flight {
    bool done{false};
    bool progressed{false};
    std::exception_ptr error{};
  };

  struct RetryToken {
    bool cancelled{false};
  };

  // Marks a background task as running so destruction waits for it to return.
  struct TaskScope {
    explicit TaskScope(Impl& impl) : impl_(impl), previous_(tls_running_controller) {
      {
        std::lock_guard<std::mutex> lock(impl_.mu_);
        ++impl_.running_tasks_;
      }
      tls_running_controller = &impl_;
    }
    ~TaskScope() {
      tls_running_controller = previous_;
      {
        std::lock_guard<std::mutex> lock(impl_.mu_);
        --impl_.running_tasks_;
      }
      impl_.idle_cv_.notify_all();
    }
    TaskScope(const TaskScope&) = delete;
    TaskScope& operator=(const TaskScope&) = delete;

    Impl& impl_;
    const void* previous_;
  };

  bool run_single_flight();
  void execute_flight(const std::shared_ptr<Flight>& flight);
  bool refresh_once();
  void install(PlannedKey& key);
  void activate_sender(int key_index, const std::string& identity);
  void trigger_background(Trigger trigger, std::optional<NoticeTarget> target = std::nullopt);
  void run_background_flight(const std::shared_ptr<Flight>& flight, Trigger trigger);
  void after_background_success(Trigger trigger, bool progressed);
  void after_background_failure(const std::exception_ptr& error);
  void schedule_backoff(Trigger trigger, int attempt);
  void on_backoff_elapsed(const std::shared_ptr<RetryToken>& token, Trigger trigger);
  void report_failure(const std::exception_ptr& error);
  std::optional<std::string> local_identity_if_needed();
  bool has_pending_work_locked(const std::optional<std::string>& local_id);
  void clear_pending_locked();
  std::function<void()> take_retry_locked();
  bool is_installed_locked(const PlannedKey& key, bool generation_mode) const;
  void record_installed_locked(const PlannedKey& key, bool generation_mode, bool receiver);

  const std::string connection_id_;
  const std::string room_id_;
  const std::int64_t connection_generation_;
  std::function<control::generated::RTCMediaKeysResource()> read_;
  const std::shared_ptr<MediaKeySink> sink_;
  const std::function<std::string()> local_identity_;
  const std::function<void(const control::OneSayError&)> failed_;
  MediaKeyDeferFn defer_;

  mutable std::mutex mu_;
  // Serializes sink calls; taken before mu_ and never while mu_ is held.
  std::mutex sink_mu_;
  std::condition_variable flight_cv_;
  std::condition_variable idle_cv_;

  std::map<std::string, std::int64_t> installed_generation_;
  std::map<std::string, std::set<std::int64_t>> installed_legacy_epochs_;
  std::set<std::string> known_peers_;
  std::map<std::string, std::int64_t> pending_notice_targets_;
  std::shared_ptr<Flight> inflight_;
  std::shared_ptr<RetryToken> retry_token_;
  std::function<void()> retry_cancel_;
  bool pending_general_{false};
  bool observed_response_{false};
  bool has_local_sender_{false};
  bool disposed_{false};
  bool reported_{false};
  int consecutive_failures_{0};
  int no_progress_retries_{0};
  int running_tasks_{0};
  std::optional<int> active_sender_key_index_{std::nullopt};
  std::string active_sender_identity_{};
};

MediaKeyController::Impl::Impl(MediaKeyControllerConfig config)
    : connection_id_(std::move(config.connection_id)),
      room_id_(std::move(config.room_id)),
      connection_generation_(config.connection_generation),
      read_(std::move(config.read)),
      sink_(std::move(config.sink)),
      local_identity_(std::move(config.local_identity)),
      failed_(std::move(config.failed)),
      defer_(std::move(config.defer)) {
  if (connection_id_.empty()) {
    throw control::OneSayError::invalid_input("connection_id must not be empty");
  }
  if (room_id_.empty()) {
    throw control::OneSayError::invalid_input("room_id must not be empty");
  }
  if (!sink_) {
    throw control::OneSayError::invalid_input("E2EE media key sink must not be null");
  }
  if (!read_) {
    if (config.control_client) {
      auto client = config.control_client;
      const std::string connection_id = connection_id_;
      read_ = [client, connection_id]() { return client->get_rtc_media_keys(connection_id).data; };
    } else if (config.server_client) {
      auto client = config.server_client;
      const std::string connection_id = connection_id_;
      read_ = [client, connection_id]() { return client->get_rtc_media_keys(connection_id).data; };
    } else {
      throw control::OneSayError::invalid_input("read, control_client, or server_client must be provided");
    }
  }
  if (!defer_) {
    defer_ = default_defer;
  }
}

bool MediaKeyController::Impl::is_installed_locked(const PlannedKey& key, bool generation_mode) const {
  if (generation_mode) {
    const auto it = installed_generation_.find(key.identity);
    return it != installed_generation_.end() && it->second >= key.ordinal;
  }
  const auto it = installed_legacy_epochs_.find(key.identity);
  return it != installed_legacy_epochs_.end() && it->second.count(key.ordinal) > 0u;
}

void MediaKeyController::Impl::record_installed_locked(const PlannedKey& key, bool generation_mode, bool receiver) {
  if (generation_mode) {
    const auto inserted = installed_generation_.emplace(key.identity, key.ordinal);
    if (!inserted.second && key.ordinal > inserted.first->second) {
      inserted.first->second = key.ordinal;
    }
  } else {
    auto& epochs = installed_legacy_epochs_[key.identity];
    epochs.insert(key.ordinal);
    // Bounded bookkeeping: keep at most the 16 ring slots of epochs per identity.
    while (epochs.size() > static_cast<std::size_t>(kE2eeKeyringSize)) {
      epochs.erase(epochs.begin());
    }
  }
  if (receiver) {
    known_peers_.insert(key.identity);
  }
}

void MediaKeyController::Impl::install(PlannedKey& key) {
  try {
    std::lock_guard<std::mutex> sink_lock(sink_mu_);
    call_sink([this, &key]() { sink_->install_media_key(key.material, key.identity, key.key_index); },
        kSinkInstallRefused);
  } catch (...) {
    control::secure_zeroize(key.material);
    throw;
  }
  control::secure_zeroize(key.material);
}

void MediaKeyController::Impl::activate_sender(int key_index, const std::string& identity) {
  std::lock_guard<std::mutex> sink_lock(sink_mu_);
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
  }
  call_sink([this, key_index, &identity]() { sink_->activate_sender_key_index(key_index, identity); },
      kSinkActivationRefused);
  std::lock_guard<std::mutex> lock(mu_);
  if (!disposed_) {
    active_sender_key_index_ = key_index;
    active_sender_identity_ = identity;
  }
}

bool MediaKeyController::Impl::refresh_once() {
  control::generated::RTCMediaKeysResource value = read_();
  ScopedResourceKeysZeroizer zero_resource{value};
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return false;
  }
  const auto issued_at = parse_iso8601_unix_ms(value.issued_at);
  if (value.connection_id != connection_id_
      || value.connection_generation != connection_generation_
      || value.media_encryption != "e2ee"
      || !issued_at.has_value()
      || value.receivers.size() > kMediaKeyMaxReceivers) {
    throw media_key_error(kInvalidResponse);
  }
  const bool generation_mode = value.key_model.has_value() && *value.key_model == "generation";
  if (!generation_mode && value.key_model.has_value()) {
    throw media_key_error(kInvalidResponse);
  }

  std::vector<PlannedKey> planned;
  planned.reserve(2u * value.receivers.size() + 2u);
  PlannedKeysZeroizer zero_planned{planned};
  std::vector<std::size_t> receivers;
  std::vector<std::size_t> sender;
  std::set<std::string> seen_receivers;
  if (generation_mode) {
    for (const auto& receiver : value.receivers) {
      if (!seen_receivers.insert(receiver.publisher_identity).second) {
        throw media_key_error("RTC media key response contains duplicate receiver identities.");
      }
      plan_generation(receiver.publisher_identity, receiver.current_key, planned);
      receivers.push_back(planned.size() - 1u);
    }
    if (value.sender.has_value()) {
      if (seen_receivers.count(value.sender->publisher_identity) > 0u) {
        throw media_key_error("RTC media key response sender collides with receiver.");
      }
      plan_generation(value.sender->publisher_identity, value.sender->current_key, planned);
      sender.push_back(planned.size() - 1u);
    }
  } else {
    const std::optional<std::int64_t> valid_until = value.expires_at.has_value()
        ? parse_iso8601_unix_ms(*value.expires_at)
        : std::nullopt;
    if (!valid_until.has_value() || *valid_until <= *issued_at
        || *valid_until - *issued_at > 2 * kLegacyEpochMs) {
      throw media_key_error(kInvalidResponse);
    }
    for (const auto& receiver : value.receivers) {
      if (!seen_receivers.insert(receiver.publisher_identity).second) {
        throw media_key_error("RTC media key response contains duplicate receiver identities.");
      }
      plan_legacy(receiver.publisher_identity, receiver.keys, *issued_at, *valid_until, planned, receivers);
    }
    if (value.sender.has_value()) {
      if (seen_receivers.count(value.sender->publisher_identity) > 0u) {
        throw media_key_error("RTC media key response sender collides with receiver.");
      }
      plan_legacy(value.sender->publisher_identity, value.sender->keys, *issued_at, *valid_until, planned, sender);
      // Install the current sender epoch LAST so it is the one activated.
      std::reverse(sender.begin(), sender.end());
    }
  }

  // Receivers FIRST, so a peer's key never lands after the local sender's.
  bool progressed = false;
  std::size_t installed_receivers = 0u;
  for (const std::size_t slot : receivers) {
    PlannedKey& key = planned[slot];
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (disposed_) {
        control::secure_zeroize(key.material);
        continue;
      }
      if (is_installed_locked(key, generation_mode)) {
        control::secure_zeroize(key.material);
        known_peers_.insert(key.identity);
        continue;
      }
    }
    install(key);
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!disposed_) record_installed_locked(key, generation_mode, true);
    }
    ++installed_receivers;
    progressed = true;
  }

  {
    std::lock_guard<std::mutex> lock(mu_);
    observed_response_ = true;
    has_local_sender_ = !sender.empty();
  }
  // Local sender LAST; re-installed whenever this refresh installed any receiver.
  bool installed_any = installed_receivers > 0u;
  std::vector<std::size_t> installed_sender;
  installed_sender.reserve(sender.size());
  for (const std::size_t slot : sender) {
    PlannedKey& key = planned[slot];
    bool fresh = false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (disposed_) {
        control::secure_zeroize(key.material);
        continue;
      }
      fresh = !is_installed_locked(key, generation_mode);
    }
    if (!fresh && !installed_any) {
      control::secure_zeroize(key.material);
      continue;
    }
    install(key);
    installed_any = true;
    if (fresh) progressed = true;
    installed_sender.push_back(slot);
  }
  // LiveKit's native key provider keeps setKey separate from the sender's active key index:
  // activate the last installed sender key once. The sender's keys count as installed only after
  // that activation returns, so a refresh after a failed activation installs and activates again.
  if (!installed_sender.empty()) {
    const PlannedKey& last_sender = planned[installed_sender.back()];
    activate_sender(last_sender.key_index, last_sender.identity);
    std::lock_guard<std::mutex> lock(mu_);
    if (!disposed_) {
      for (const std::size_t slot : installed_sender) {
        record_installed_locked(planned[slot], generation_mode, false);
      }
    }
  }
  return progressed;
}

void MediaKeyController::Impl::execute_flight(const std::shared_ptr<Flight>& flight) {
  bool progressed = false;
  std::exception_ptr error;
  try {
    progressed = refresh_once();
  } catch (...) {
    error = std::current_exception();
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    flight->progressed = progressed;
    flight->error = error;
    flight->done = true;
    if (inflight_ == flight) inflight_.reset();
  }
  flight_cv_.notify_all();
}

bool MediaKeyController::Impl::run_single_flight() {
  std::shared_ptr<Flight> flight;
  bool leader = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) {
      throw media_key_error("RTC media keys are closed.");
    }
    if (inflight_) {
      flight = inflight_;
    } else {
      flight = std::make_shared<Flight>();
      inflight_ = flight;
      leader = true;
    }
  }
  if (leader) {
    execute_flight(flight);
  }
  std::exception_ptr error;
  bool progressed = false;
  {
    std::unique_lock<std::mutex> lock(mu_);
    flight_cv_.wait(lock, [&flight]() { return flight->done; });
    error = flight->error;
    progressed = flight->progressed;
  }
  if (error) {
    std::rethrow_exception(error);
  }
  return progressed;
}

std::optional<std::string> MediaKeyController::Impl::local_identity_if_needed() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!local_identity_ || !observed_response_ || has_local_sender_) return std::nullopt;
  }
  try {
    return local_identity_();
  } catch (...) {
    return std::nullopt;
  }
}

bool MediaKeyController::Impl::has_pending_work_locked(const std::optional<std::string>& local_id) {
  const bool drop_local = observed_response_ && !has_local_sender_
      && local_id.has_value() && !local_id->empty();
  for (auto it = pending_notice_targets_.begin(); it != pending_notice_targets_.end();) {
    if (drop_local && it->first == *local_id) {
      it = pending_notice_targets_.erase(it);
      continue;
    }
    const auto installed = installed_generation_.find(it->first);
    if (installed != installed_generation_.end() && installed->second >= it->second) {
      it = pending_notice_targets_.erase(it);
      continue;
    }
    ++it;
  }
  return pending_general_ || !pending_notice_targets_.empty();
}

void MediaKeyController::Impl::clear_pending_locked() {
  pending_general_ = false;
  pending_notice_targets_.clear();
}

std::function<void()> MediaKeyController::Impl::take_retry_locked() {
  std::function<void()> cancel;
  if (retry_token_) {
    retry_token_->cancelled = true;
    retry_token_.reset();
    cancel = std::move(retry_cancel_);
    retry_cancel_ = nullptr;
  }
  return cancel;
}

void MediaKeyController::Impl::report_failure(const std::exception_ptr& error) {
  std::function<void(const control::OneSayError&)> callback;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (reported_ || disposed_) return;
    reported_ = true;
    callback = failed_;
  }
  if (!callback) return;
  const control::OneSayError reported = to_reported_error(error);
  try {
    callback(reported);
  } catch (...) {
  }
}

void MediaKeyController::Impl::trigger_background(Trigger trigger, std::optional<NoticeTarget> target) {
  std::shared_ptr<Flight> flight;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    if (inflight_) {
      if (target.has_value()) {
        const auto inserted = pending_notice_targets_.emplace(target->identity, target->key_generation);
        if (!inserted.second && target->key_generation > inserted.first->second) {
          inserted.first->second = target->key_generation;
        }
      } else {
        pending_general_ = true;
      }
      return;
    }
    flight = std::make_shared<Flight>();
    inflight_ = flight;
  }
  auto self = shared_from_this();
  try {
    (void)defer_(std::chrono::milliseconds(0), [self, flight, trigger]() {
      self->run_background_flight(flight, trigger);
    });
  } catch (...) {
    const std::exception_ptr error = std::current_exception();
    {
      std::lock_guard<std::mutex> lock(mu_);
      flight->error = error;
      flight->done = true;
      if (inflight_ == flight) inflight_.reset();
    }
    flight_cv_.notify_all();
    report_failure(error);
  }
}

void MediaKeyController::Impl::run_background_flight(const std::shared_ptr<Flight>& flight, Trigger trigger) {
  TaskScope scope(*this);
  bool skip = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    skip = disposed_;
  }
  if (skip) {
    // Disposed before the task started: complete the flight without reading.
    {
      std::lock_guard<std::mutex> lock(mu_);
      flight->done = true;
      if (inflight_ == flight) inflight_.reset();
    }
    flight_cv_.notify_all();
    return;
  }
  execute_flight(flight);
  bool progressed = false;
  std::exception_ptr error;
  {
    std::lock_guard<std::mutex> lock(mu_);
    progressed = flight->progressed;
    error = flight->error;
  }
  if (error) {
    after_background_failure(error);
  } else {
    after_background_success(trigger, progressed);
  }
}

void MediaKeyController::Impl::after_background_success(Trigger trigger, bool progressed) {
  const auto local_id = local_identity_if_needed();
  std::function<void()> cancel;
  bool again = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    consecutive_failures_ = 0;
    if (progressed) {
      no_progress_retries_ = 0;
      reported_ = false;
      cancel = take_retry_locked();
    } else if (trigger == Trigger::kSelfHeal) {
      ++no_progress_retries_;
    }
    if (has_pending_work_locked(local_id)) {
      clear_pending_locked();
      again = progressed || no_progress_retries_ < kMediaKeyMaxBackoffRetries;
    }
  }
  if (cancel) cancel();
  if (again) trigger_background(Trigger::kNotice);
}

void MediaKeyController::Impl::after_background_failure(const std::exception_ptr& error) {
  bool report = false;
  int attempt = 0;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    clear_pending_locked();
    if (is_non_retryable(error)) {
      report = true;
    } else {
      ++consecutive_failures_;
      if (consecutive_failures_ <= kMediaKeyMaxBackoffRetries) {
        attempt = consecutive_failures_ - 1;
      } else {
        report = true;
      }
    }
  }
  if (report) {
    report_failure(error);
  } else {
    schedule_backoff(Trigger::kRetry, attempt);
  }
}

void MediaKeyController::Impl::schedule_backoff(Trigger trigger, int attempt) {
  auto token = std::make_shared<RetryToken>();
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_ || retry_token_) return;
    retry_token_ = token;
  }
  const int last = static_cast<int>(kMediaKeyBackoffMs.size()) - 1;
  const auto slot = static_cast<std::size_t>(std::min(std::max(0, attempt), last));
  const std::chrono::milliseconds wait(kMediaKeyBackoffMs[slot]);
  auto self = shared_from_this();
  std::function<void()> cancel;
  try {
    cancel = defer_(wait, [self, token, trigger]() { self->on_backoff_elapsed(token, trigger); });
  } catch (...) {
    std::lock_guard<std::mutex> lock(mu_);
    if (retry_token_ == token) retry_token_.reset();
    return;
  }
  bool kept = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (retry_token_ == token && !token->cancelled) {
      retry_cancel_ = std::move(cancel);
      kept = true;
    }
  }
  if (!kept && cancel) cancel();
}

void MediaKeyController::Impl::on_backoff_elapsed(const std::shared_ptr<RetryToken>& token, Trigger trigger) {
  TaskScope scope(*this);
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (token->cancelled || retry_token_ != token) return;
    retry_token_.reset();
    retry_cancel_ = nullptr;
    if (disposed_) return;
  }
  trigger_background(trigger);
}

void MediaKeyController::Impl::schedule_self_heal() {
  bool now = false;
  int attempt = 0;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    if (inflight_) {
      if (no_progress_retries_ < kMediaKeyMaxBackoffRetries && consecutive_failures_ < kMediaKeyMaxBackoffRetries) {
        pending_general_ = true;
      }
      return;
    }
    if (retry_token_) return;
    if (no_progress_retries_ >= kMediaKeyMaxBackoffRetries || consecutive_failures_ >= kMediaKeyMaxBackoffRetries) {
      return;
    }
    if (no_progress_retries_ == 0 && consecutive_failures_ == 0) {
      now = true;
    } else {
      attempt = std::max(no_progress_retries_, consecutive_failures_) - 1;
    }
  }
  if (now) {
    trigger_background(Trigger::kSelfHeal);
  } else {
    schedule_backoff(Trigger::kSelfHeal, attempt);
  }
}

void MediaKeyController::Impl::refresh() {
  const bool progressed = run_single_flight();
  const auto local_id = local_identity_if_needed();
  std::function<void()> cancel;
  bool again = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    consecutive_failures_ = 0;
    if (progressed) {
      no_progress_retries_ = 0;
      reported_ = false;
      cancel = take_retry_locked();
    }
    if (has_pending_work_locked(local_id)) {
      clear_pending_locked();
      again = true;
    }
  }
  if (cancel) cancel();
  if (again) trigger_background(Trigger::kNotice);
}

void MediaKeyController::Impl::on_rotation_notice(const std::uint8_t* payload, std::size_t size) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
  }
  const auto notice = parse_rotation_notice(payload, size, room_id_);
  if (!notice.has_value()) return;
  const auto local_id = local_identity_if_needed();
  std::function<void()> cancel;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    if (observed_response_ && !has_local_sender_ && local_id.has_value()
        && *local_id == notice->publisher_identity) {
      return;
    }
    const auto installed = installed_generation_.find(notice->publisher_identity);
    if (installed != installed_generation_.end() && installed->second >= notice->key_generation) {
      return;
    }
    // A server-origin notice with a strictly newer generation resets self-heal and failure backoff.
    consecutive_failures_ = 0;
    no_progress_retries_ = 0;
    reported_ = false;
    cancel = take_retry_locked();
  }
  if (cancel) cancel();
  trigger_background(Trigger::kNotice, NoticeTarget{notice->publisher_identity, notice->key_generation});
}

void MediaKeyController::Impl::on_track_subscribed(std::string_view publisher_identity) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_ || !is_native_identity(publisher_identity)) return;
    if (known_peers_.count(std::string(publisher_identity)) > 0u) return;
  }
  schedule_self_heal();
}

void MediaKeyController::Impl::on_reconnected() {
  std::function<void()> cancel;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (disposed_) return;
    consecutive_failures_ = 0;
    no_progress_retries_ = 0;
    reported_ = false;
    cancel = take_retry_locked();
  }
  if (cancel) cancel();
  trigger_background(Trigger::kReconnected);
}

void MediaKeyController::Impl::on_local_track_published() {
  std::exception_ptr error;
  {
    std::lock_guard<std::mutex> sink_lock(sink_mu_);
    int key_index = 0;
    std::string identity;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (disposed_ || !active_sender_key_index_.has_value()) return;
      key_index = *active_sender_key_index_;
      identity = active_sender_identity_;
    }
    // Runs inside a LiveKit RoomDelegate callback: a sink failure is reported, never thrown.
    try {
      call_sink([this, key_index, &identity]() { sink_->activate_sender_key_index(key_index, identity); },
          kSinkActivationRefused);
    } catch (...) {
      error = std::current_exception();
    }
  }
  if (error) report_failure(error);
}

void MediaKeyController::Impl::dispose() noexcept {
  std::function<void()> cancel;
  {
    std::lock_guard<std::mutex> lock(mu_);
    disposed_ = true;
    clear_pending_locked();
    cancel = take_retry_locked();
    installed_generation_.clear();
    installed_legacy_epochs_.clear();
    known_peers_.clear();
    active_sender_key_index_.reset();
    active_sender_identity_.clear();
  }
  if (cancel) {
    try {
      cancel();
    } catch (...) {
    }
  }
}

void MediaKeyController::Impl::wait_for_running_tasks() {
  if (tls_running_controller == this) return;
  std::unique_lock<std::mutex> lock(mu_);
  idle_cv_.wait(lock, [this]() { return running_tasks_ == 0; });
}

std::optional<int> MediaKeyController::Impl::active_sender_key_index() const {
  std::lock_guard<std::mutex> lock(mu_);
  return active_sender_key_index_;
}

MediaKeyController::MediaKeyController(MediaKeyControllerConfig config)
    : impl_(std::make_shared<Impl>(std::move(config))) {}

MediaKeyController::~MediaKeyController() {
  if (impl_) {
    impl_->dispose();
    impl_->wait_for_running_tasks();
  }
}

void MediaKeyController::refresh() {
  impl_->refresh();
}

void MediaKeyController::on_rotation_notice(const std::uint8_t* payload, std::size_t size) {
  impl_->on_rotation_notice(payload, size);
}

void MediaKeyController::on_rotation_notice(const std::vector<std::uint8_t>& payload) {
  impl_->on_rotation_notice(payload.data(), payload.size());
}

void MediaKeyController::on_encryption_error(std::string_view /*participant_identity*/) {
  impl_->schedule_self_heal();
}

void MediaKeyController::on_track_subscribed(std::string_view publisher_identity) {
  impl_->on_track_subscribed(publisher_identity);
}

void MediaKeyController::on_reconnected() {
  impl_->on_reconnected();
}

void MediaKeyController::on_local_track_published() {
  impl_->on_local_track_published();
}

void MediaKeyController::dispose() noexcept {
  impl_->dispose();
}

std::optional<int> MediaKeyController::active_sender_key_index() const {
  return impl_->active_sender_key_index();
}

} // namespace onesay::rtc
