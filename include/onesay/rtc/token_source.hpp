#pragma once
#ifndef ONESAY_RTC_TOKEN_SOURCE_HPP
#define ONESAY_RTC_TOKEN_SOURCE_HPP

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "onesay/control/client.hpp"
#include "onesay/control/generated/generated_models.hpp"
#include "onesay/control/generated/generated_spec.hpp"
#include "onesay/rtc/consent.hpp"

namespace onesay::rtc {

inline constexpr int kMaxRoomPreparationAttempts = 20;
inline constexpr int kMaxRoomPreparationRetryDelayMs = 5000;
// The default agent profile for Mode C device-initiated calls: "call", the Environment's realtime Agent, the one profile
// OneSay offers. The service refuses any other profile with resource_not_found.
inline constexpr std::string_view kDefaultDeviceAgentProfile = "call";

// Pre-join LiveKit server URL and participant token ready to pass directly into
// unmodified upstream livekit::Room::connect(server_url, participant_token, options).
struct TokenResponse {
  std::string server_url{};
  std::string participant_token{};
  std::string participant_name{};
  std::string room_name{};

  // Securely zeroizes participant_token in place immediately after handoff to LiveKit.
  void clear_token() noexcept;
};

// Non-secret metadata captured from the latest successful pre-join admission.
struct AdmissionSnapshot {
  std::string room_id{};
  std::string connection_id{};
  std::string participant_id{};
  std::string agent_call_link_id{};
  std::int64_t connection_generation{0};
  std::optional<ConsentSnapshot> consent{std::nullopt};
  control::generated::RTCConnectionCapabilities capabilities{};
  std::string microphone_publication_id{};
};

// Optional runtime hooks for deterministic testing (sleep & idempotency generator).
struct TokenSourceOptions {
  // Returns true if sleep completed normally, false if interrupted/cancelled.
  std::function<bool(int delay_ms, const std::shared_ptr<std::atomic<bool>>& cancel_flag)> sleep_fn{};
  control::IdempotencyKeyGenerator idempotency_generator{};
};

// Mode A: Anonymous shareable Agent Call Link (/v1/agent-calls/join).
struct GuestTokenSourceConfig {
  control::generated::OneSayEnvironment environment{control::generated::OneSayEnvironment::production()};
  std::string join_secret{};
  std::string display_name{};
  std::optional<std::string> rejoin_secret{std::nullopt};
  std::optional<control::generated::VisitorContentConsentDecisionInput> visitor_content_consent{std::nullopt};
  std::optional<std::string> protocol_digest{std::nullopt};
  std::optional<std::string> idempotency_key{std::nullopt};
  std::shared_ptr<control::HttpTransport> transport{};
};

// Mode B: Authenticated Room admission (/v1/rtc/connections).
struct AuthenticatedTokenSourceConfig {
  std::shared_ptr<control::ControlClient> control_client{};
  std::shared_ptr<control::ServerClient> server_client{};
  std::string room_id{};
  std::string app_session_id{};
  std::optional<std::string> delegation_id{std::nullopt};
  std::optional<std::string> media_encryption{std::nullopt};
  std::optional<std::string> microphone_source_id{std::nullopt};
  std::optional<control::generated::RTCConnectionAgentOptions> agent{std::nullopt};
  std::optional<std::string> idempotency_key{std::nullopt};
};

// Mode C: Device-initiated Agent Call (/v1/devices/{device_id}/agent-calls).
// Device-principal requests NEVER send OneSay-Registry-Digest.
struct DeviceTokenSourceConfig {
  control::generated::OneSayEnvironment environment{control::generated::OneSayEnvironment::production()};
  std::string device_id{};
  std::string agent_profile{std::string(kDefaultDeviceAgentProfile)};
  std::optional<std::string> source_id{std::nullopt};
  control::TokenProvider device_token_provider{};
  std::optional<std::string> idempotency_key{std::nullopt};
  std::shared_ptr<control::HttpTransport> transport{};
};

// Thread-safe LiveKit-native pre-join TokenSource across Guest, Authenticated, and Device modes.
// - Zero client wall-clock JWT exp checks (livekit-server validates exp authoritatively).
// - Zero post-join Control mutation calls or local call-expiry/renewal timers.
// - Guest join_secret and rejoin_secret live solely in zeroizable byte buffers cleared on
//   clear_secrets() and destruction; late in-flight responses never write back secrets.
class TokenSource {
 public:
  static std::shared_ptr<TokenSource> create_guest(
      GuestTokenSourceConfig config,
      TokenSourceOptions options = {});

  static std::shared_ptr<TokenSource> create_authenticated(
      AuthenticatedTokenSourceConfig config,
      TokenSourceOptions options = {});

  static std::shared_ptr<TokenSource> create_device(
      DeviceTokenSourceConfig config,
      TokenSourceOptions options = {});

  ~TokenSource();

  TokenSource(const TokenSource&) = delete;
  TokenSource& operator=(const TokenSource&) = delete;

  bool is_cleared() const;
  bool has_cached_rejoin_secret() const;
  std::optional<AdmissionSnapshot> last_admission() const;

  // Cancels all in-flight admission calls and 202 polling sleeps, zeroizes in-memory
  // join_secret and rejoin_secret buffers, and blocks late responses from writing back.
  void clear_secrets() noexcept;

  // Fetches fresh pre-join LiveKit server URL and participant token.
  TokenResponse fetch(std::string_view participant_name_override = {});

  // Guest visitor content delivery consent mutations using in-memory seat secrets.
  control::generated::VisitorContentConsentResource grant_visitor_consent(
      std::string_view notice_version = {},
      std::string_view idempotency_key = {});

  control::generated::VisitorContentConsentResource withdraw_visitor_consent(
      std::string_view idempotency_key = {});

 private:
  enum class Mode {
    Guest,
    Authenticated,
    Device,
  };

  struct TrackedCall {
    std::uint64_t id{0u};
    std::uint64_t epoch{0u};
    std::shared_ptr<std::atomic<bool>> cancel_flag{};
  };

  TokenSource(Mode mode, TokenSourceOptions options);

  TokenResponse fetch_guest(std::string_view participant_name_override);
  TokenResponse fetch_authenticated(std::string_view participant_name_override);
  TokenResponse fetch_device(std::string_view participant_name_override);

  TrackedCall begin_tracked_call();
  void end_tracked_call(std::uint64_t id) noexcept;
  void sleep_interruptible(int delay_ms, const TrackedCall& tracked);
  std::string next_idempotency_key(const std::optional<std::string>& configured, bool delegated);
  std::string resolve_explicit_or_fresh_key(std::string_view explicit_key);
  void update_admission_consent_locked(const control::generated::VisitorContentConsentResource& res);

  Mode mode_;
  GuestTokenSourceConfig guest_cfg_{};
  AuthenticatedTokenSourceConfig auth_cfg_{};
  DeviceTokenSourceConfig device_cfg_{};
  std::shared_ptr<control::ControlClient> guest_client_{};
  std::shared_ptr<control::ControlClient> device_client_{};

  std::function<bool(int, const std::shared_ptr<std::atomic<bool>>&)> sleep_fn_{};
  control::IdempotencyKeyGenerator id_gen_{};

  mutable std::mutex mu_;
  std::condition_variable sleep_cv_;
  bool cleared_{false};
  std::uint64_t clear_epoch_{0u};
  bool used_initial_key_{false};
  std::vector<std::uint8_t> join_secret_bytes_{};
  std::vector<std::uint8_t> rejoin_secret_bytes_{};
  std::optional<AdmissionSnapshot> last_admission_{std::nullopt};
  std::uint64_t next_call_id_{0u};
  std::map<std::uint64_t, std::shared_ptr<std::atomic<bool>>> active_cancels_{};
};

} // namespace onesay::rtc

#endif // ONESAY_RTC_TOKEN_SOURCE_HPP
