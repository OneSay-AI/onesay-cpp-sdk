#pragma once
#ifndef ONESAY_RTC_E2EE_HPP
#define ONESAY_RTC_E2EE_HPP

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "onesay/control/client.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_models.hpp"

namespace onesay::rtc {

inline constexpr int kDefaultE2eePollIntervalMs = 15000;
inline constexpr int kMinE2eePollIntervalMs = 50;
inline constexpr std::size_t kE2eeMediaKeyByteLength = 32;
inline constexpr int kE2eeKeyringSize = 16;

// Parses an RFC 3339 / ISO-8601 timestamp (including variable-length fractional seconds
// and Z / +/-HH:MM offsets) into Unix milliseconds since epoch.
std::optional<std::int64_t> parse_iso8601_unix_ms(std::string_view raw) noexcept;

// Sink interface receiving validated 32-byte E2EE media keys for installation into
// LiveKit's key provider plus sender key-index activation notifications.
//
// Important: E2eeKeyPoller zeroizes key_data immediately after install_media_key returns;
// implementations that retain key bytes beyond the call must make their own copy.
class MediaKeySink {
 public:
  virtual ~MediaKeySink() = default;
  virtual void install_media_key(
      const std::vector<std::uint8_t>& key_data,
      const std::string& participant_identity,
      int key_index) = 0;
  virtual void activate_sender_key_index(
      int key_index,
      const std::string& participant_identity) = 0;
};

struct E2eeKeyPollErrorEvent {
  control::OneSayError error;
  bool retained_existing_keys{true};
};

struct E2eePollerStats {
  std::size_t installed_key_count{0u};
  int successful_polls{0};
  int consecutive_failures{0};
  std::optional<std::int64_t> active_sender_epoch{std::nullopt};
  std::optional<int> active_sender_key_index{std::nullopt};
};

struct E2eeKeyPollerConfig {
  std::string connection_id{};
  std::int64_t connection_generation{0};
  std::shared_ptr<control::ControlClient> control_client{};
  std::shared_ptr<control::ServerClient> server_client{};
  std::function<control::generated::RTCMediaKeysResource()> fetch_keys{};
  std::shared_ptr<MediaKeySink> sink{};
  int poll_interval_ms{kDefaultE2eePollIntervalMs};
  std::function<void(const E2eeKeyPollErrorEvent&)> on_error{};
  // When true, derives 32-byte per-participant/epoch subkeys via RFC 5869 HKDF-SHA256
  // before invoking MediaKeySink::install_media_key. When false (default), passes the
  // decoded 32-byte key directly for upstream LiveKit HKDF key providers.
  bool derive_hkdf{false};
  std::vector<std::uint8_t> hkdf_salt{};
  std::string hkdf_info_prefix{};
  // Optional clock override returning Unix milliseconds for deterministic unit testing.
  std::function<std::int64_t()> now_unix_ms{};
};

// Opt-in 15-second poller for GET /v1/rtc/connections/{connection_id}/media-keys:
// - Installs receiver keys and future sender epochs before active sender epochs.
// - Copies key material for MediaKeySink and immediately zeroizes temporary buffers.
// - Retains existing installed keys on transient HTTP / 429 errors without dropping the call.
class E2eeKeyPoller {
 public:
  explicit E2eeKeyPoller(E2eeKeyPollerConfig config);
  ~E2eeKeyPoller();

  E2eeKeyPoller(const E2eeKeyPoller&) = delete;
  E2eeKeyPoller& operator=(const E2eeKeyPoller&) = delete;

  E2eePollerStats stats() const;

  // Executes a single media-key fetch and installs any new receiver/sender keys.
  // Returns true on success; on error retains existing keys, notifies on_error, and returns false.
  bool refresh_once();

  // Starts background polling every poll_interval_ms (default 15,000 ms).
  void start(bool immediate_refresh = true);

  // Stops background polling and pending future-epoch activations, joining all worker threads.
  void stop() noexcept;

 private:
  struct ValidatedKeyEntry {
    std::string identity{};
    std::int64_t epoch{0};
    int key_index{0};
    std::int64_t starts_at_ms{0};
    std::string encoded_key{};
  };

  struct PendingActivation {
    std::string identity{};
    std::int64_t epoch{0};
    int key_index{0};
    std::chrono::steady_clock::time_point wake_time{};
  };

  void apply_resource(const control::generated::RTCMediaKeysResource& res);
  void install_if_needed(const ValidatedKeyEntry& entry);
  void schedule_sender_activation(const ValidatedKeyEntry& entry, std::int64_t now_ms);
  void cancel_pending_activation();
  void activation_loop();
  void record_failure(const control::OneSayError& err);
  std::int64_t current_unix_ms() const;

  std::string connection_id_;
  std::int64_t connection_generation_{0};
  std::function<control::generated::RTCMediaKeysResource()> fetch_keys_;
  std::shared_ptr<MediaKeySink> sink_;
  int poll_interval_ms_{kDefaultE2eePollIntervalMs};
  std::function<void(const E2eeKeyPollErrorEvent&)> on_error_;
  bool derive_hkdf_{false};
  std::vector<std::uint8_t> hkdf_salt_;
  std::string hkdf_info_prefix_;
  std::function<std::int64_t()> now_unix_ms_;

  mutable std::mutex mu_;
  std::condition_variable poll_cv_;
  std::condition_variable act_cv_;
  bool stopped_{false};
  bool running_{false};
  bool activation_thread_started_{false};
  std::set<std::pair<std::string, std::int64_t>> installed_keys_;
  int successful_polls_{0};
  int consecutive_failures_{0};
  std::optional<std::int64_t> active_sender_epoch_{std::nullopt};
  std::optional<int> active_sender_key_index_{std::nullopt};
  std::optional<PendingActivation> pending_activation_{std::nullopt};
  std::thread poll_thread_;
  std::thread activation_thread_;
};

} // namespace onesay::rtc

#endif // ONESAY_RTC_E2EE_HPP
