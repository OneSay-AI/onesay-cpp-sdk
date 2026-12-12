#include "onesay/rtc/e2ee.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

#include "onesay/control/crypto.hpp"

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

struct ScopedBytesZeroizer {
  std::vector<std::uint8_t>& buf;
  ~ScopedBytesZeroizer() { control::secure_zeroize(buf); }
};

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

E2eeKeyPoller::E2eeKeyPoller(E2eeKeyPollerConfig config)
    : connection_id_(std::move(config.connection_id)),
      connection_generation_(config.connection_generation),
      fetch_keys_(std::move(config.fetch_keys)),
      sink_(std::move(config.sink)),
      poll_interval_ms_(config.poll_interval_ms),
      on_error_(std::move(config.on_error)),
      derive_hkdf_(config.derive_hkdf),
      hkdf_salt_(std::move(config.hkdf_salt)),
      hkdf_info_prefix_(std::move(config.hkdf_info_prefix)),
      now_unix_ms_(std::move(config.now_unix_ms)) {
  if (connection_id_.empty()) {
    throw control::OneSayError::invalid_input("connection_id must not be empty");
  }
  if (!sink_) {
    throw control::OneSayError::invalid_input("E2EE media key sink must not be null");
  }
  if (!fetch_keys_) {
    if (config.control_client) {
      auto ctrl = config.control_client;
      const std::string conn_id = connection_id_;
      fetch_keys_ = [ctrl, conn_id]() {
        return ctrl->get_rtc_media_keys(conn_id).data;
      };
    } else if (config.server_client) {
      auto srv = config.server_client;
      const std::string conn_id = connection_id_;
      fetch_keys_ = [srv, conn_id]() {
        return srv->get_rtc_media_keys(conn_id).data;
      };
    } else {
      throw control::OneSayError::invalid_input("fetch_keys, control_client, or server_client must be provided");
    }
  }
  if (poll_interval_ms_ <= 0) {
    poll_interval_ms_ = kDefaultE2eePollIntervalMs;
  }
  if (poll_interval_ms_ < kMinE2eePollIntervalMs) {
    poll_interval_ms_ = kMinE2eePollIntervalMs;
  }
}

E2eeKeyPoller::~E2eeKeyPoller() {
  stop();
  control::secure_zeroize(hkdf_salt_);
}

std::int64_t E2eeKeyPoller::current_unix_ms() const {
  if (now_unix_ms_) {
    return now_unix_ms_();
  }
  const auto now_tp = std::chrono::system_clock::now();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now_tp.time_since_epoch()).count();
}

E2eePollerStats E2eeKeyPoller::stats() const {
  std::lock_guard<std::mutex> lock(mu_);
  E2eePollerStats s;
  s.installed_key_count = installed_keys_.size();
  s.successful_polls = successful_polls_;
  s.consecutive_failures = consecutive_failures_;
  s.active_sender_epoch = active_sender_epoch_;
  s.active_sender_key_index = active_sender_key_index_;
  return s;
}

bool E2eeKeyPoller::refresh_once() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (stopped_) return false;
  }
  try {
    auto res = fetch_keys_();
    ScopedResourceKeysZeroizer zero_res{res};
    apply_resource(res);
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!stopped_) {
        consecutive_failures_ = 0;
        ++successful_polls_;
      }
    }
    return true;
  } catch (const control::OneSayError& err) {
    record_failure(err);
    return false;
  } catch (const std::exception& ex) {
    record_failure(control::OneSayError::network(
        std::string("E2EE media key refresh failed: ") + ex.what(), true));
    return false;
  }
}

void E2eeKeyPoller::start(bool immediate_refresh) {
  std::lock_guard<std::mutex> lock(mu_);
  if (stopped_ || running_) return;
  running_ = true;
  poll_thread_ = std::thread([this, immediate_refresh]() {
    if (immediate_refresh) {
      (void)refresh_once();
    }
    while (true) {
      {
        std::unique_lock<std::mutex> lk(mu_);
        poll_cv_.wait_for(lk, std::chrono::milliseconds(poll_interval_ms_), [this]() { return stopped_; });
        if (stopped_) return;
      }
      (void)refresh_once();
    }
  });
}

void E2eeKeyPoller::stop() noexcept {
  {
    std::lock_guard<std::mutex> lock(mu_);
    stopped_ = true;
    running_ = false;
    pending_activation_.reset();
    active_sender_epoch_.reset();
    active_sender_key_index_.reset();
    installed_keys_.clear();
  }
  poll_cv_.notify_all();
  act_cv_.notify_all();
  if (poll_thread_.joinable()) {
    poll_thread_.join();
  }
  if (activation_thread_.joinable()) {
    activation_thread_.join();
  }
}

void E2eeKeyPoller::record_failure(const control::OneSayError& err) {
  std::function<void(const E2eeKeyPollErrorEvent&)> cb;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (stopped_) return;
    ++consecutive_failures_;
    cb = on_error_;
  }
  if (cb) {
    cb(E2eeKeyPollErrorEvent{err, true});
  }
}

void E2eeKeyPoller::apply_resource(const control::generated::RTCMediaKeysResource& res) {
  if (res.connection_id != connection_id_
      || res.connection_generation != connection_generation_
      || res.media_encryption != "e2ee") {
    throw control::OneSayError::response_invalid(
        "RTC media key response does not match the active E2EE connection",
        0, "", "sdk.rtc_encryption");
  }

  auto validate_entries = [](const std::vector<control::generated::RTCMediaKeyEntry>& entries,
                             const std::string& identity) {
    if (identity.empty()) {
      throw control::OneSayError::response_invalid(
          "RTC media key publisher identity must not be empty",
          0, "", "sdk.rtc_encryption");
    }
    std::vector<ValidatedKeyEntry> out;
    out.reserve(entries.size());
    for (const auto& entry : entries) {
      if (entry.epoch < 0) {
        throw control::OneSayError::response_invalid(
            "RTC media key epoch must be non-negative",
            0, "", "sdk.rtc_encryption");
      }
      if (entry.key_index < 0 || entry.key_index >= kE2eeKeyringSize) {
        throw control::OneSayError::response_invalid(
            "RTC media key index is outside 0..15",
            0, "", "sdk.rtc_encryption");
      }
      const int expected_idx = static_cast<int>(entry.epoch % kE2eeKeyringSize);
      if (entry.key_index != expected_idx) {
        throw control::OneSayError::response_invalid(
            "RTC media key index does not match epoch % 16",
            0, "", "sdk.rtc_encryption");
      }
      const auto starts_ms = parse_iso8601_unix_ms(entry.starts_at);
      const auto ends_ms = parse_iso8601_unix_ms(entry.ends_at);
      if (!starts_ms.has_value() || !ends_ms.has_value() || *ends_ms <= *starts_ms) {
        throw control::OneSayError::response_invalid(
            "RTC media key starts_at/ends_at must be valid RFC 3339 timestamps with ends_at > starts_at",
            0, "", "sdk.rtc_encryption");
      }
      auto decoded = control::base64_decode(entry.key, false);
      const std::size_t n = decoded.has_value() ? decoded->size() : 0u;
      if (decoded.has_value()) {
        control::secure_zeroize(*decoded);
      }
      if (!decoded.has_value() || n != kE2eeMediaKeyByteLength) {
        throw control::OneSayError::response_invalid(
            "RTC media key material must decode to 32 bytes",
            0, "", "sdk.rtc_encryption");
      }
      out.push_back(ValidatedKeyEntry{
          identity, entry.epoch, entry.key_index, *starts_ms, entry.key});
    }
    return out;
  };

  std::vector<ValidatedKeyEntry> validated_receivers;
  std::vector<ValidatedKeyEntry> validated_sender;
  struct ScopedValidatedZeroizer {
    std::vector<ValidatedKeyEntry>& receivers;
    std::vector<ValidatedKeyEntry>& sender;
    ~ScopedValidatedZeroizer() {
      for (auto& e : receivers) control::secure_zeroize(e.encoded_key);
      for (auto& e : sender) control::secure_zeroize(e.encoded_key);
    }
  } zero_validated{validated_receivers, validated_sender};

  for (const auto& recv : res.receivers) {
    if (!recv.keys.has_value()) continue;
    auto entries = validate_entries(*recv.keys, recv.publisher_identity);
    for (auto& e : entries) {
      validated_receivers.push_back(std::move(e));
    }
  }

  if (res.sender.has_value() && res.sender->keys.has_value()) {
    validated_sender = validate_entries(*res.sender->keys, res.sender->publisher_identity);
    std::sort(validated_sender.begin(), validated_sender.end(),
              [](const ValidatedKeyEntry& a, const ValidatedKeyEntry& b) {
                return a.epoch < b.epoch;
              });
  }

  const std::int64_t now_ms = current_unix_ms();

  // 1. Install receiver keys (future epochs first so decryption is ready ahead of rotation).
  std::sort(validated_receivers.begin(), validated_receivers.end(),
            [](const ValidatedKeyEntry& a, const ValidatedKeyEntry& b) {
              if (a.epoch != b.epoch) return a.epoch > b.epoch;
              return a.identity < b.identity;
            });
  for (const auto& entry : validated_receivers) {
    install_if_needed(entry);
  }

  if (validated_sender.empty()) {
    return;
  }

  // 2. Stage future sender epochs BEFORE current/active sender epochs in the 16-slot keyring.
  for (auto it = validated_sender.rbegin(); it != validated_sender.rend(); ++it) {
    install_if_needed(*it);
  }

  // 3. Determine active eligible sender epoch (or earliest staged epoch for bootstrap clock skew).
  const ValidatedKeyEntry* latest_eligible = nullptr;
  for (const auto& entry : validated_sender) {
    if (entry.starts_at_ms <= now_ms) {
      latest_eligible = &entry;
    }
  }

  const ValidatedKeyEntry* chosen_active = nullptr;
  bool should_activate = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (stopped_) return;
    if (latest_eligible != nullptr) {
      chosen_active = latest_eligible;
    } else if (!active_sender_epoch_.has_value()) {
      chosen_active = &validated_sender.front();
    }
    should_activate = chosen_active != nullptr
        && (!active_sender_epoch_.has_value() || chosen_active->epoch > *active_sender_epoch_);
  }

  if (should_activate) {
    sink_->activate_sender_key_index(chosen_active->key_index, chosen_active->identity);
    std::lock_guard<std::mutex> lock(mu_);
    if (!stopped_ && (!active_sender_epoch_.has_value() || chosen_active->epoch > *active_sender_epoch_)) {
      active_sender_epoch_ = chosen_active->epoch;
      active_sender_key_index_ = chosen_active->key_index;
    }
  }

  // 4. Schedule next future sender epoch activation (if within 1 hour).
  std::optional<std::int64_t> active_epoch;
  {
    std::lock_guard<std::mutex> lock(mu_);
    active_epoch = active_sender_epoch_;
  }
  const ValidatedKeyEntry* next_future = nullptr;
  for (const auto& entry : validated_sender) {
    if (entry.starts_at_ms > now_ms && (!active_epoch.has_value() || entry.epoch > *active_epoch)) {
      next_future = &entry;
      break;
    }
  }
  if (next_future != nullptr) {
    schedule_sender_activation(*next_future, now_ms);
  } else {
    cancel_pending_activation();
  }
}

void E2eeKeyPoller::install_if_needed(const ValidatedKeyEntry& entry) {
  const auto key_id = std::make_pair(entry.identity, entry.epoch);
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (stopped_ || installed_keys_.count(key_id) > 0u) {
      return;
    }
  }

  auto decoded = control::base64_decode(entry.encoded_key, false);
  if (!decoded.has_value() || decoded->size() != kE2eeMediaKeyByteLength) {
    if (decoded.has_value()) control::secure_zeroize(*decoded);
    throw control::OneSayError::response_invalid(
        "RTC media key material must decode to 32 bytes",
        0, "", "sdk.rtc_encryption");
  }
  ScopedBytesZeroizer zero_raw{*decoded};

  std::vector<std::uint8_t> derived;
  ScopedBytesZeroizer zero_derived{derived};
  const std::vector<std::uint8_t>* key_to_install = &(*decoded);
  if (derive_hkdf_) {
    const std::string info_str = hkdf_info_prefix_ + entry.identity + ":" + std::to_string(entry.epoch);
    const std::vector<std::uint8_t> info_bytes(info_str.begin(), info_str.end());
    derived = control::hkdf_sha256(*decoded, hkdf_salt_, info_bytes, kE2eeMediaKeyByteLength);
    key_to_install = &derived;
  }

  // Pass an isolated defensive copy to sink, then zeroize temporary copy immediately on return.
  std::vector<std::uint8_t> sink_copy = *key_to_install;
  ScopedBytesZeroizer zero_copy{sink_copy};
  sink_->install_media_key(sink_copy, entry.identity, entry.key_index);

  std::lock_guard<std::mutex> lock(mu_);
  if (!stopped_) {
    installed_keys_.insert(key_id);
  }
}

void E2eeKeyPoller::schedule_sender_activation(const ValidatedKeyEntry& entry, std::int64_t now_ms) {
  const std::int64_t delay_ms = entry.starts_at_ms > now_ms ? (entry.starts_at_ms - now_ms) : 0LL;
  constexpr std::int64_t kOneHourMs = 3600LL * 1000LL;
  // Defer epochs starting more than an hour away to subsequent periodic polls without premature clamping.
  if (delay_ms > kOneHourMs) {
    cancel_pending_activation();
    return;
  }

  std::lock_guard<std::mutex> lock(mu_);
  if (stopped_) return;
  if (pending_activation_.has_value() && pending_activation_->epoch == entry.epoch) {
    return;
  }
  // Store only non-secret activation metadata (never retain Base64 key material in pending_activation_).
  pending_activation_ = PendingActivation{
      entry.identity,
      entry.epoch,
      entry.key_index,
      std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms)};
  if (!activation_thread_started_) {
    activation_thread_started_ = true;
    activation_thread_ = std::thread([this]() { activation_loop(); });
  }
  act_cv_.notify_one();
}

void E2eeKeyPoller::cancel_pending_activation() {
  std::lock_guard<std::mutex> lock(mu_);
  pending_activation_.reset();
  act_cv_.notify_one();
}

void E2eeKeyPoller::activation_loop() {
  while (true) {
    std::optional<PendingActivation> due_entry;
    {
      std::unique_lock<std::mutex> lock(mu_);
      act_cv_.wait(lock, [this]() { return stopped_ || pending_activation_.has_value(); });
      if (stopped_) return;
      const auto target_epoch = pending_activation_->epoch;
      const auto wake_time = pending_activation_->wake_time;
      act_cv_.wait_until(lock, wake_time, [this, target_epoch]() {
        return stopped_ || !pending_activation_.has_value()
            || pending_activation_->epoch != target_epoch;
      });
      if (stopped_) return;
      if (!pending_activation_.has_value() || pending_activation_->epoch != target_epoch) {
        continue;
      }
      if (std::chrono::steady_clock::now() < pending_activation_->wake_time) {
        continue;
      }
      auto entry = std::move(*pending_activation_);
      pending_activation_.reset();
      const auto key_id = std::make_pair(entry.identity, entry.epoch);
      if (installed_keys_.count(key_id) == 0u) {
        continue;
      }
      if (active_sender_epoch_.has_value() && entry.epoch <= *active_sender_epoch_) {
        continue;
      }
      due_entry = std::move(entry);
    }

    if (due_entry.has_value()) {
      try {
        sink_->activate_sender_key_index(due_entry->key_index, due_entry->identity);
        std::lock_guard<std::mutex> lock(mu_);
        if (!stopped_ && (!active_sender_epoch_.has_value() || due_entry->epoch > *active_sender_epoch_)) {
          active_sender_epoch_ = due_entry->epoch;
          active_sender_key_index_ = due_entry->key_index;
        }
      } catch (const std::exception& ex) {
        record_failure(control::OneSayError::response_invalid(
            std::string("failed activating scheduled E2EE sender key index: ") + ex.what(),
            0, "", "sdk.rtc_encryption"));
      }
    }
  }
}

} // namespace onesay::rtc
