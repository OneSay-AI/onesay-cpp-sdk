#include "onesay/rtc/token_source.hpp"

#include <chrono>
#include <utility>

#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/idempotency.hpp"

namespace onesay::rtc {

namespace {

inline constexpr std::size_t kGuestSecretLength = 43;
inline constexpr std::size_t kMaxServerUrlLength = 2048;
inline constexpr std::size_t kMaxJwtLength = 8192;

bool is_valid_guest_secret(std::string_view raw) noexcept {
  if (raw.size() != kGuestSecretLength) return false;
  for (char ch : raw) {
    const bool ok = (ch >= 'A' && ch <= 'Z')
                 || (ch >= 'a' && ch <= 'z')
                 || (ch >= '0' && ch <= '9')
                 || ch == '-' || ch == '_';
    if (!ok) return false;
  }
  return true;
}

void validate_display_name(std::string_view name) {
  const std::string_view trimmed = control::trim_whitespace(name);
  if (trimmed.empty() || trimmed.size() > 128u || control::has_ascii_control(trimmed)) {
    throw control::OneSayError::invalid_input("display_name must be 1..128 non-control characters");
  }
}

bool is_admitted_connection_state(std::string_view state) noexcept {
  return state == "active" || state == "admitted" || state == "connected" || state == "ready" || state == "created";
}

// Validates connection material structure (type == "livekit", wss:// or loopback ws://,
// 3-segment JWT shape <= 8192 bytes) WITHOUT any client-side wall-clock JWT exp check.
std::pair<std::string, std::string> validate_connection_material(
    const control::generated::RTCConnectionMaterial& mat,
    int status_code,
    const std::string& request_id) {
  if (mat.type != "livekit") {
    throw control::OneSayError::response_invalid(
        "unsupported RTC connection material type '" + mat.type + "'",
        status_code,
        request_id);
  }
  const std::string_view url = control::trim_whitespace(mat.server_url);
  if (url.empty() || url.size() > kMaxServerUrlLength
      || control::has_ascii_control(url) || control::has_any_whitespace(url)
      || url.find('#') != std::string_view::npos || url.find('\\') != std::string_view::npos) {
    throw control::OneSayError::response_invalid(
        "RTC connection material server_url is invalid",
        status_code,
        request_id);
  }
  const std::size_t scheme_sep = url.find("://");
  if (scheme_sep == std::string_view::npos || scheme_sep == 0u) {
    throw control::OneSayError::response_invalid(
        "RTC connection material server_url is missing scheme",
        status_code,
        request_id);
  }
  const std::string scheme = control::generated::detail::to_ascii_lower(url.substr(0, scheme_sep));
  const std::string_view rest = url.substr(scheme_sep + 3u);
  const std::size_t slash = rest.find('/');
  const std::string_view authority = slash == std::string_view::npos ? rest : rest.substr(0, slash);
  if (authority.empty() || authority.find('@') != std::string_view::npos) {
    throw control::OneSayError::response_invalid(
        "RTC connection material server_url authority is invalid",
        status_code,
        request_id);
  }

  std::string host;
  bool ipv6_loopback = false;
  if (authority.front() == '[') {
    const std::size_t close = authority.find(']');
    if (close == std::string_view::npos || close <= 1u) {
      throw control::OneSayError::response_invalid("invalid IPv6 host in server_url", status_code, request_id);
    }
    const std::string_view inner = authority.substr(1u, close - 1u);
    if (!control::generated::detail::parse_ipv6_literal(inner, ipv6_loopback)) {
      throw control::OneSayError::response_invalid("invalid IPv6 host in server_url", status_code, request_id);
    }
    host = ipv6_loopback ? "::1" : control::generated::detail::to_ascii_lower(inner);
  } else {
    const std::size_t colon = authority.find(':');
    const std::string_view host_part = colon == std::string_view::npos ? authority : authority.substr(0, colon);
    host = control::generated::detail::to_ascii_lower(host_part);
  }

  const bool is_loopback = ipv6_loopback || host == "localhost" || host == "127.0.0.1";
  if (!(scheme == "wss" || (scheme == "ws" && is_loopback))) {
    throw control::OneSayError::response_invalid(
        "RTC connection material server_url must use wss:// (or loopback ws://)",
        status_code,
        request_id);
  }

  const std::string_view tok = control::trim_whitespace(mat.access_token);
  if (tok.empty() || tok.size() > kMaxJwtLength
      || control::has_ascii_control(tok) || control::has_any_whitespace(tok)) {
    throw control::OneSayError::response_invalid(
        "RTC connection material access_token is invalid",
        status_code,
        request_id);
  }
  const std::size_t d1 = tok.find('.');
  const std::size_t d2 = d1 == std::string_view::npos ? std::string_view::npos : tok.find('.', d1 + 1u);
  if (d1 == std::string_view::npos || d1 == 0u || d2 == std::string_view::npos
      || d2 <= d1 + 1u || d2 + 1u >= tok.size()
      || tok.find('.', d2 + 1u) != std::string_view::npos) {
    throw control::OneSayError::response_invalid(
        "RTC connection material access_token must be a 3-segment JWT",
        status_code,
        request_id);
  }

  return {std::string(url), std::string(tok)};
}

struct ScopedStringZeroizer {
  std::string& ref;
  ~ScopedStringZeroizer() { control::secure_zeroize(ref); }
};

struct ScopedOptionalStringZeroizer {
  std::optional<std::string>& ref;
  ~ScopedOptionalStringZeroizer() {
    if (ref.has_value()) {
      control::secure_zeroize(*ref);
    }
  }
};

} // namespace

void TokenResponse::clear_token() noexcept {
  control::secure_zeroize(participant_token);
}

TokenSource::TokenSource(Mode mode, TokenSourceOptions options)
    : mode_(mode),
      sleep_fn_(std::move(options.sleep_fn)),
      id_gen_(options.idempotency_generator
                  ? std::move(options.idempotency_generator)
                  : control::IdempotencyKeyGenerator([]() { return control::generate_idempotency_key(); })) {}

TokenSource::~TokenSource() {
  clear_secrets();
}

std::shared_ptr<TokenSource> TokenSource::create_guest(
    GuestTokenSourceConfig config,
    TokenSourceOptions options) {
  control::ControlClientConfig client_cfg;
  client_cfg.environment = config.environment;
  client_cfg.transport = config.transport;
  auto guest_client = std::make_shared<control::ControlClient>(std::move(client_cfg));

  auto ts = std::shared_ptr<TokenSource>(new TokenSource(Mode::Guest, std::move(options)));
  ts->guest_client_ = std::move(guest_client);
  ts->join_secret_bytes_.assign(config.join_secret.begin(), config.join_secret.end());
  if (config.rejoin_secret.has_value()) {
    ts->rejoin_secret_bytes_.assign(config.rejoin_secret->begin(), config.rejoin_secret->end());
  }
  // Zeroize raw secret strings in stored config struct so secrets live solely in byte buffers.
  control::secure_zeroize(config.join_secret);
  if (config.rejoin_secret.has_value()) {
    control::secure_zeroize(*config.rejoin_secret);
    config.rejoin_secret.reset();
  }
  ts->guest_cfg_ = std::move(config);
  return ts;
}

std::shared_ptr<TokenSource> TokenSource::create_authenticated(
    AuthenticatedTokenSourceConfig config,
    TokenSourceOptions options) {
  if (!config.control_client && !config.server_client) {
    throw control::OneSayError::invalid_input("either control_client or server_client must be provided");
  }
  if (config.control_client && config.server_client) {
    throw control::OneSayError::invalid_input("provide either control_client or server_client, not both");
  }
  auto ts = std::shared_ptr<TokenSource>(new TokenSource(Mode::Authenticated, std::move(options)));
  ts->auth_cfg_ = std::move(config);
  return ts;
}

std::shared_ptr<TokenSource> TokenSource::create_device(
    DeviceTokenSourceConfig config,
    TokenSourceOptions options) {
  if (!config.device_token_provider) {
    throw control::OneSayError::invalid_input("device_token_provider must not be empty");
  }
  if (control::trim_whitespace(config.agent_profile).empty()) {
    config.agent_profile = std::string(kDefaultDeviceAgentProfile);
  }

  control::ControlClientConfig dev_cfg;
  dev_cfg.environment = config.environment;
  dev_cfg.token_provider = config.device_token_provider;
  dev_cfg.transport = config.transport;
  // Device-principal operations NEVER attach OneSay-Registry-Digest.
  auto dev_client = std::make_shared<control::ControlClient>(std::move(dev_cfg));

  auto ts = std::shared_ptr<TokenSource>(new TokenSource(Mode::Device, std::move(options)));
  ts->device_client_ = std::move(dev_client);
  ts->device_cfg_ = std::move(config);
  return ts;
}

bool TokenSource::is_cleared() const {
  std::lock_guard<std::mutex> lock(mu_);
  return cleared_;
}

bool TokenSource::has_cached_rejoin_secret() const {
  std::lock_guard<std::mutex> lock(mu_);
  return !cleared_ && !rejoin_secret_bytes_.empty();
}

std::optional<AdmissionSnapshot> TokenSource::last_admission() const {
  std::lock_guard<std::mutex> lock(mu_);
  return last_admission_;
}

void TokenSource::clear_secrets() noexcept {
  std::vector<std::shared_ptr<std::atomic<bool>>> flags;
  {
    std::lock_guard<std::mutex> lock(mu_);
    cleared_ = true;
    ++clear_epoch_;
    flags.reserve(active_cancels_.size());
    for (const auto& kv : active_cancels_) {
      flags.push_back(kv.second);
    }
    active_cancels_.clear();
    control::secure_zeroize(join_secret_bytes_);
    control::secure_zeroize(rejoin_secret_bytes_);
    last_admission_.reset();
  }
  for (const auto& flag : flags) {
    if (flag) flag->store(true, std::memory_order_release);
  }
  sleep_cv_.notify_all();
}

TokenSource::TrackedCall TokenSource::begin_tracked_call() {
  std::lock_guard<std::mutex> lock(mu_);
  if (cleared_) {
    throw control::OneSayError::cancelled("token source secrets have been cleared");
  }
  const std::uint64_t id = ++next_call_id_;
  auto flag = std::make_shared<std::atomic<bool>>(false);
  active_cancels_[id] = flag;
  return TrackedCall{id, clear_epoch_, std::move(flag)};
}

void TokenSource::end_tracked_call(std::uint64_t id) noexcept {
  std::lock_guard<std::mutex> lock(mu_);
  active_cancels_.erase(id);
}

void TokenSource::sleep_interruptible(int delay_ms, const TrackedCall& tracked) {
  if (delay_ms <= 0) return;
  if (sleep_fn_) {
    const bool ok = sleep_fn_(delay_ms, tracked.cancel_flag);
    if (!ok || (tracked.cancel_flag && tracked.cancel_flag->load(std::memory_order_acquire))) {
      throw control::OneSayError::cancelled("token source sleep cancelled");
    }
    return;
  }
  std::unique_lock<std::mutex> lock(mu_);
  sleep_cv_.wait_for(lock, std::chrono::milliseconds(delay_ms), [&]() {
    return cleared_ || clear_epoch_ != tracked.epoch
        || (tracked.cancel_flag && tracked.cancel_flag->load(std::memory_order_acquire));
  });
  if (cleared_ || clear_epoch_ != tracked.epoch
      || (tracked.cancel_flag && tracked.cancel_flag->load(std::memory_order_acquire))) {
    throw control::OneSayError::cancelled("token source sleep cancelled");
  }
}

std::string TokenSource::next_idempotency_key(const std::optional<std::string>& configured, bool delegated) {
  // Atomically inspect and consume initial key under mutex to prevent concurrent TOCTOU races.
  bool use_configured = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (configured.has_value() && !configured->empty() && (delegated || !used_initial_key_)) {
      use_configured = true;
      used_initial_key_ = true;
    }
  }
  if (use_configured) {
    return control::validate_idempotency_key(*configured);
  }
  return control::validate_idempotency_key(id_gen_());
}

std::string TokenSource::resolve_explicit_or_fresh_key(std::string_view explicit_key) {
  if (!explicit_key.empty()) {
    return control::validate_idempotency_key(explicit_key);
  }
  return control::validate_idempotency_key(id_gen_());
}

void TokenSource::update_admission_consent_locked(const control::generated::VisitorContentConsentResource& res) {
  if (!last_admission_.has_value()) return;
  if (const auto snap = parse_consent_snapshot(res.state, res.consent_epoch); snap.has_value()) {
    ConsentReducer reducer(last_admission_->consent);
    if (reducer.apply(*snap)) {
      last_admission_->consent = reducer.current();
    }
  }
}

TokenResponse TokenSource::fetch(std::string_view participant_name_override) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_) {
      throw control::OneSayError::cancelled("token source secrets have been cleared");
    }
  }
  switch (mode_) {
    case Mode::Guest:
      return fetch_guest(participant_name_override);
    case Mode::Authenticated:
      return fetch_authenticated(participant_name_override);
    case Mode::Device:
      return fetch_device(participant_name_override);
  }
  throw control::OneSayError::invalid_input("unsupported token source mode");
}

TokenResponse TokenSource::fetch_guest(std::string_view participant_name_override) {
  const std::string display_name = participant_name_override.empty()
      ? guest_cfg_.display_name
      : std::string(participant_name_override);
  validate_display_name(display_name);

  std::string join_secret;
  std::string current_rejoin;
  bool has_rejoin = false;
  ScopedStringZeroizer zero_join{join_secret};
  ScopedStringZeroizer zero_rejoin{current_rejoin};

  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_) {
      throw control::OneSayError::cancelled("token source secrets have been cleared");
    }
    join_secret.assign(join_secret_bytes_.begin(), join_secret_bytes_.end());
    has_rejoin = !rejoin_secret_bytes_.empty();
    if (has_rejoin) {
      current_rejoin.assign(rejoin_secret_bytes_.begin(), rejoin_secret_bytes_.end());
    }
  }

  if (!is_valid_guest_secret(join_secret)) {
    throw control::OneSayError::invalid_input("join_secret must be a 43-character URL-safe token ([A-Za-z0-9_-])");
  }
  if (has_rejoin && !is_valid_guest_secret(current_rejoin)) {
    throw control::OneSayError::invalid_input("rejoin_secret must be a 43-character URL-safe token ([A-Za-z0-9_-])");
  }

  const std::string req_key = next_idempotency_key(guest_cfg_.idempotency_key, false);

  control::generated::AgentCallJoinRequest join_req;
  join_req.join_secret = join_secret;
  join_req.display_name = display_name;
  if (has_rejoin) {
    join_req.rejoin_secret = current_rejoin;
  } else {
    // Only submit initial consent when no rejoin_secret exists yet, so retries after a
    // transient initial join failure preserve initial visitor consent.
    join_req.visitor_content_consent = guest_cfg_.visitor_content_consent;
  }

  const TrackedCall tracked = begin_tracked_call();
  control::CallOptions opts;
  opts.idempotency_key = req_key;
  opts.cancel_flag = tracked.cancel_flag;
  if (guest_cfg_.protocol_digest.has_value() && !guest_cfg_.protocol_digest->empty()) {
    opts.registry_digest = *guest_cfg_.protocol_digest;
  }

  control::ApiResponse<control::generated::AgentCallJoinResource> resp;
  try {
    resp = guest_client_->join_agent_call(join_req, opts);
  } catch (...) {
    control::secure_zeroize(join_req.join_secret);
    if (join_req.rejoin_secret.has_value()) control::secure_zeroize(*join_req.rejoin_secret);
    end_tracked_call(tracked.id);
    throw;
  }
  control::secure_zeroize(join_req.join_secret);
  if (join_req.rejoin_secret.has_value()) control::secure_zeroize(*join_req.rejoin_secret);
  end_tracked_call(tracked.id);

  auto res = std::move(resp.data);
  ScopedStringZeroizer zero_res_token{res.connection_material.access_token};
  ScopedOptionalStringZeroizer zero_res_rejoin{res.rejoin_secret};
  if (res.room_id.empty()) {
    throw control::OneSayError::response_invalid("guest admission response is missing room_id", resp.status_code, resp.request_id);
  }
  if (!is_admitted_connection_state(res.state) || res.revoked_at.has_value()) {
    throw control::OneSayError::response_invalid("guest admission returned non-connectable connection state", resp.status_code, resp.request_id);
  }
  auto [server_url, participant_token] = validate_connection_material(res.connection_material, resp.status_code, resp.request_id);
  control::secure_zeroize(res.connection_material.access_token);
  if (res.rejoin_secret.has_value() && !is_valid_guest_secret(*res.rejoin_secret)) {
    control::secure_zeroize(participant_token);
    throw control::OneSayError::response_invalid("guest admission returned a malformed rejoin_secret", resp.status_code, resp.request_id);
  }

  auto consent_snap = parse_consent_snapshot(res.content_consent_state, res.content_consent_epoch);
  if (!consent_snap.has_value()) {
    consent_snap = parse_consent_from_jwt_claims(participant_token);
  }

  // Re-check cleared_ and clear_epoch_ under mutex BEFORE writing back rejoin_secret or last_admission.
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_ || clear_epoch_ != tracked.epoch) {
      if (res.rejoin_secret.has_value()) control::secure_zeroize(*res.rejoin_secret);
      control::secure_zeroize(participant_token);
      throw control::OneSayError::cancelled("token source secrets were cleared while admission was in flight");
    }
    if (res.rejoin_secret.has_value()) {
      control::secure_zeroize(rejoin_secret_bytes_);
      rejoin_secret_bytes_.assign(res.rejoin_secret->begin(), res.rejoin_secret->end());
      control::secure_zeroize(*res.rejoin_secret);
    }
    AdmissionSnapshot snap;
    snap.room_id = res.room_id;
    snap.connection_id = res.connection_id;
    snap.participant_id = res.participant_id;
    snap.agent_call_link_id = res.agent_call_link_id;
    snap.connection_generation = res.connection_generation;
    snap.consent = consent_snap;
    snap.capabilities = res.capabilities;
    snap.microphone_publication_id = res.microphone_publication.publication_id;
    last_admission_ = std::move(snap);
  }

  return TokenResponse{
      std::move(server_url),
      std::move(participant_token),
      display_name,
      res.room_id};
}

TokenResponse TokenSource::fetch_authenticated(std::string_view participant_name_override) {
  if (auth_cfg_.room_id.empty() || auth_cfg_.app_session_id.empty()) {
    throw control::OneSayError::invalid_input("room_id and app_session_id must not be empty");
  }
  const bool is_delegated = auth_cfg_.delegation_id.has_value()
      && !control::trim_whitespace(*auth_cfg_.delegation_id).empty();
  if (is_delegated && (!auth_cfg_.idempotency_key.has_value() || auth_cfg_.idempotency_key->empty())) {
    throw control::OneSayError::invalid_input(
        "delegated RTC connections require an explicit Consent-bound idempotency_key");
  }

  const std::string base_key = next_idempotency_key(auth_cfg_.idempotency_key, is_delegated);

  control::generated::RTCConnectionCreateRequest payload;
  payload.room_id = auth_cfg_.room_id;
  payload.app_session_id = auth_cfg_.app_session_id;
  payload.media_encryption = auth_cfg_.media_encryption;
  payload.microphone_source_id = auth_cfg_.microphone_source_id;
  payload.agent = auth_cfg_.agent;

  std::string current_key = base_key;
  for (int attempt = 0; attempt <= kMaxRoomPreparationAttempts; ++attempt) {
    const TrackedCall tracked = begin_tracked_call();
    control::CallOptions opts;
    opts.idempotency_key = current_key;
    opts.cancel_flag = tracked.cancel_flag;
    if (is_delegated) {
      opts.delegation_id = *auth_cfg_.delegation_id;
    }

    control::ApiResponse<control::RtcConnectionCreateResult> resp;
    try {
      resp = auth_cfg_.control_client
          ? auth_cfg_.control_client->create_rtc_connection(payload, opts)
          : auth_cfg_.server_client->create_rtc_connection(payload, opts);
    } catch (...) {
      end_tracked_call(tracked.id);
      throw;
    }
    end_tracked_call(tracked.id);

    if (resp.data.admitted.has_value()) {
      auto res = std::move(*resp.data.admitted);
      ScopedStringZeroizer zero_auth_token{res.connection_material.access_token};
      if (res.room_id != auth_cfg_.room_id) {
        throw control::OneSayError::response_invalid("RTC connection admission targeted a different room", resp.status_code, resp.request_id);
      }
      if (res.app_session_id != auth_cfg_.app_session_id) {
        throw control::OneSayError::response_invalid("RTC connection admission targeted a different application session", resp.status_code, resp.request_id);
      }
      if (!is_admitted_connection_state(res.state) || res.revoked_at.has_value()) {
        throw control::OneSayError::response_invalid("RTC connection admission returned non-connectable state", resp.status_code, resp.request_id);
      }
      auto [server_url, participant_token] = validate_connection_material(res.connection_material, resp.status_code, resp.request_id);
      control::secure_zeroize(res.connection_material.access_token);
      const auto consent_snap = parse_consent_from_jwt_claims(participant_token);

      {
        std::lock_guard<std::mutex> lock(mu_);
        if (cleared_ || clear_epoch_ != tracked.epoch) {
          control::secure_zeroize(participant_token);
          throw control::OneSayError::cancelled("token source secrets were cleared while admission was in flight");
        }
        AdmissionSnapshot snap;
        snap.room_id = res.room_id;
        snap.connection_id = res.connection_id;
        snap.participant_id = res.participant_id;
        snap.connection_generation = res.connection_generation;
        snap.consent = consent_snap;
        snap.capabilities = res.capabilities;
        if (res.microphone_publication.has_value()) {
          snap.microphone_publication_id = res.microphone_publication->publication_id;
        }
        last_admission_ = std::move(snap);
      }

      return TokenResponse{
          std::move(server_url),
          std::move(participant_token),
          std::string(participant_name_override),
          res.room_id};
    }

    if (resp.data.preparing.has_value()) {
      const auto& prep = *resp.data.preparing;
      if (prep.room_id != auth_cfg_.room_id) {
        throw control::OneSayError::response_invalid("RTC room preparation response targeted a different room", resp.status_code, resp.request_id);
      }
      if (prep.state != "preparing" || prep.retry_after_ms < 1) {
        throw control::OneSayError::response_invalid("RTC room preparation response has invalid state or retry_after_ms", resp.status_code, resp.request_id);
      }
      const int clamped_ms = prep.retry_after_ms > kMaxRoomPreparationRetryDelayMs
          ? kMaxRoomPreparationRetryDelayMs
          : prep.retry_after_ms;
      if (is_delegated || attempt >= kMaxRoomPreparationAttempts) {
        throw control::OneSayError(
            control::generated::ErrorCode::ServiceUnavailable,
            "service_unavailable",
            resp.status_code,
            "sdk.rtc_room_preparing",
            is_delegated
                ? "room is preparing; delegated connection requires a fresh Consent-bound retry"
                : "room preparation did not complete within maximum retry attempts",
            resp.request_id,
            clamped_ms,
            std::nullopt,
            true);
      }
      // Pre-validate 255-byte idempotency key ceiling BEFORE sleeping.
      try {
        current_key = control::derive_room_preparation_key(base_key, attempt + 1);
      } catch (const control::OneSayError&) {
        throw control::OneSayError(
            control::generated::ErrorCode::ServiceUnavailable,
            "service_unavailable",
            resp.status_code,
            "sdk.rtc_room_preparing",
            "room is preparing; retry with a shorter idempotency key",
            resp.request_id,
            clamped_ms,
            std::nullopt,
            true);
      }
      const TrackedCall sleep_tracked = begin_tracked_call();
      try {
        sleep_interruptible(clamped_ms, sleep_tracked);
      } catch (...) {
        end_tracked_call(sleep_tracked.id);
        throw;
      }
      end_tracked_call(sleep_tracked.id);
      continue;
    }

    throw control::OneSayError::response_invalid("RTC connection admission returned an empty payload", resp.status_code, resp.request_id);
  }

  throw control::OneSayError(
      control::generated::ErrorCode::ServiceUnavailable,
      "service_unavailable",
      202,
      "sdk.rtc_room_preparing",
      "room preparation did not complete",
      {},
      std::nullopt,
      std::nullopt,
      true);
}

TokenResponse TokenSource::fetch_device(std::string_view participant_name_override) {
  if (control::trim_whitespace(device_cfg_.device_id).empty()) {
    throw control::OneSayError::invalid_input("device_id must not be empty");
  }
  const std::string profile = control::trim_whitespace(device_cfg_.agent_profile).empty()
      ? std::string(kDefaultDeviceAgentProfile)
      : device_cfg_.agent_profile;

  const std::string base_key = next_idempotency_key(device_cfg_.idempotency_key, false);

  control::generated::DeviceAgentCallStartRequest payload;
  payload.agent_profile = profile;
  payload.source_id = device_cfg_.source_id;

  std::string current_key = base_key;
  for (int attempt = 0; attempt <= kMaxRoomPreparationAttempts; ++attempt) {
    const TrackedCall tracked = begin_tracked_call();
    control::CallOptions opts;
    opts.idempotency_key = current_key;
    opts.cancel_flag = tracked.cancel_flag;

    control::ApiResponse<control::DeviceAgentCallStartResult> resp;
    try {
      resp = device_client_->start_device_agent_call(device_cfg_.device_id, payload, opts);
    } catch (...) {
      end_tracked_call(tracked.id);
      throw;
    }
    end_tracked_call(tracked.id);

    if (resp.data.started.has_value()) {
      auto res = std::move(*resp.data.started);
      ScopedStringZeroizer zero_dev_token{res.connection.connection_material.access_token};
      if (res.room_id.empty()) {
        throw control::OneSayError::response_invalid("device agent call response is missing room_id", resp.status_code, resp.request_id);
      }
      if (!is_admitted_connection_state(res.connection.state) || res.connection.revoked_at.has_value()) {
        throw control::OneSayError::response_invalid("device agent call returned non-connectable connection state", resp.status_code, resp.request_id);
      }
      auto [server_url, participant_token] = validate_connection_material(
          res.connection.connection_material, resp.status_code, resp.request_id);
      control::secure_zeroize(res.connection.connection_material.access_token);
      const auto consent_snap = parse_consent_from_jwt_claims(participant_token);

      {
        std::lock_guard<std::mutex> lock(mu_);
        if (cleared_ || clear_epoch_ != tracked.epoch) {
          control::secure_zeroize(participant_token);
          throw control::OneSayError::cancelled("token source secrets were cleared while admission was in flight");
        }
        AdmissionSnapshot snap;
        snap.room_id = res.room_id;
        snap.connection_id = res.connection.connection_id;
        snap.participant_id = res.connection.participant_id;
        snap.connection_generation = res.connection.connection_generation;
        snap.consent = consent_snap;
        snap.capabilities = res.connection.capabilities;
        snap.microphone_publication_id = res.publication.publication_id;
        last_admission_ = std::move(snap);
      }

      return TokenResponse{
          std::move(server_url),
          std::move(participant_token),
          std::string(participant_name_override),
          res.room_id};
    }

    if (resp.data.preparing.has_value()) {
      const auto& prep = *resp.data.preparing;
      if (prep.state != "preparing" || prep.retry_after_ms < 1) {
        throw control::OneSayError::response_invalid("device call room preparation response has invalid state or retry_after_ms", resp.status_code, resp.request_id);
      }
      const int clamped_ms = prep.retry_after_ms > kMaxRoomPreparationRetryDelayMs
          ? kMaxRoomPreparationRetryDelayMs
          : prep.retry_after_ms;
      if (attempt >= kMaxRoomPreparationAttempts) {
        throw control::OneSayError(
            control::generated::ErrorCode::ServiceUnavailable,
            "service_unavailable",
            resp.status_code,
            "sdk.rtc_room_preparing",
            "device call room preparation did not complete within maximum retry attempts",
            resp.request_id,
            clamped_ms,
            std::nullopt,
            true);
      }
      try {
        current_key = control::derive_room_preparation_key(base_key, attempt + 1);
      } catch (const control::OneSayError&) {
        throw control::OneSayError(
            control::generated::ErrorCode::ServiceUnavailable,
            "service_unavailable",
            resp.status_code,
            "sdk.rtc_room_preparing",
            "room is preparing; retry with a shorter idempotency key",
            resp.request_id,
            clamped_ms,
            std::nullopt,
            true);
      }
      const TrackedCall sleep_tracked = begin_tracked_call();
      try {
        sleep_interruptible(clamped_ms, sleep_tracked);
      } catch (...) {
        end_tracked_call(sleep_tracked.id);
        throw;
      }
      end_tracked_call(sleep_tracked.id);
      continue;
    }

    throw control::OneSayError::response_invalid("device agent call returned an empty payload", resp.status_code, resp.request_id);
  }

  throw control::OneSayError(
      control::generated::ErrorCode::ServiceUnavailable,
      "service_unavailable",
      202,
      "sdk.rtc_room_preparing",
      "device call room preparation did not complete",
      {},
      std::nullopt,
      std::nullopt,
      true);
}

control::generated::VisitorContentConsentResource TokenSource::grant_visitor_consent(
    std::string_view notice_version,
    std::string_view idempotency_key) {
  if (mode_ != Mode::Guest) {
    throw control::OneSayError::invalid_input("grant_visitor_consent is only available in guest mode");
  }
  std::string join_secret;
  std::string rejoin_secret;
  ScopedStringZeroizer zero_join{join_secret};
  ScopedStringZeroizer zero_rejoin{rejoin_secret};
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_) {
      throw control::OneSayError::cancelled("token source secrets have been cleared");
    }
    if (join_secret_bytes_.empty() || rejoin_secret_bytes_.empty()) {
      throw control::OneSayError(
          control::generated::ErrorCode::ResourceStateInvalid,
          "resource_state_invalid",
          0,
          "sdk.guest_secrets_unavailable",
          "guest seat secrets are unavailable; join the call before mutating visitor consent",
          {},
          std::nullopt,
          std::nullopt,
          false);
    }
    join_secret.assign(join_secret_bytes_.begin(), join_secret_bytes_.end());
    rejoin_secret.assign(rejoin_secret_bytes_.begin(), rejoin_secret_bytes_.end());
  }

  const std::string req_key = resolve_explicit_or_fresh_key(idempotency_key);
  control::generated::VisitorConsentRequest req;
  req.join_secret = join_secret;
  req.rejoin_secret = rejoin_secret;
  if (!notice_version.empty()) {
    req.notice_version = std::string(notice_version);
  }

  const TrackedCall tracked = begin_tracked_call();
  control::CallOptions opts;
  opts.idempotency_key = req_key;
  opts.cancel_flag = tracked.cancel_flag;
  if (guest_cfg_.protocol_digest.has_value() && !guest_cfg_.protocol_digest->empty()) {
    opts.registry_digest = *guest_cfg_.protocol_digest;
  }

  control::ApiResponse<control::generated::VisitorContentConsentResource> resp;
  try {
    resp = guest_client_->grant_visitor_content_consent(req, opts);
  } catch (...) {
    control::secure_zeroize(req.join_secret);
    control::secure_zeroize(req.rejoin_secret);
    end_tracked_call(tracked.id);
    throw;
  }
  control::secure_zeroize(req.join_secret);
  control::secure_zeroize(req.rejoin_secret);
  end_tracked_call(tracked.id);

  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_ || clear_epoch_ != tracked.epoch) {
      throw control::OneSayError::cancelled("token source secrets were cleared while consent mutation was in flight");
    }
    update_admission_consent_locked(resp.data);
  }
  return resp.data;
}

control::generated::VisitorContentConsentResource TokenSource::withdraw_visitor_consent(
    std::string_view idempotency_key) {
  if (mode_ != Mode::Guest) {
    throw control::OneSayError::invalid_input("withdraw_visitor_consent is only available in guest mode");
  }
  std::string join_secret;
  std::string rejoin_secret;
  ScopedStringZeroizer zero_join{join_secret};
  ScopedStringZeroizer zero_rejoin{rejoin_secret};
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_) {
      throw control::OneSayError::cancelled("token source secrets have been cleared");
    }
    if (join_secret_bytes_.empty() || rejoin_secret_bytes_.empty()) {
      throw control::OneSayError(
          control::generated::ErrorCode::ResourceStateInvalid,
          "resource_state_invalid",
          0,
          "sdk.guest_secrets_unavailable",
          "guest seat secrets are unavailable; join the call before withdrawing visitor consent",
          {},
          std::nullopt,
          std::nullopt,
          false);
    }
    join_secret.assign(join_secret_bytes_.begin(), join_secret_bytes_.end());
    rejoin_secret.assign(rejoin_secret_bytes_.begin(), rejoin_secret_bytes_.end());
  }

  const std::string req_key = resolve_explicit_or_fresh_key(idempotency_key);
  control::generated::VisitorConsentWithdrawRequest req;
  req.join_secret = join_secret;
  req.rejoin_secret = rejoin_secret;

  const TrackedCall tracked = begin_tracked_call();
  control::CallOptions opts;
  opts.idempotency_key = req_key;
  opts.cancel_flag = tracked.cancel_flag;
  if (guest_cfg_.protocol_digest.has_value() && !guest_cfg_.protocol_digest->empty()) {
    opts.registry_digest = *guest_cfg_.protocol_digest;
  }

  control::ApiResponse<control::generated::VisitorContentConsentResource> resp;
  try {
    resp = guest_client_->withdraw_visitor_content_consent(req, opts);
  } catch (...) {
    control::secure_zeroize(req.join_secret);
    control::secure_zeroize(req.rejoin_secret);
    end_tracked_call(tracked.id);
    throw;
  }
  control::secure_zeroize(req.join_secret);
  control::secure_zeroize(req.rejoin_secret);
  end_tracked_call(tracked.id);

  {
    std::lock_guard<std::mutex> lock(mu_);
    if (cleared_ || clear_epoch_ != tracked.epoch) {
      throw control::OneSayError::cancelled("token source secrets were cleared while consent mutation was in flight");
    }
    update_admission_consent_locked(resp.data);
  }
  return resp.data;
}

} // namespace onesay::rtc
