#pragma once
#ifndef ONESAY_RTC_E2EE_HPP
#define ONESAY_RTC_E2EE_HPP

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "onesay/control/client.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_models.hpp"

namespace onesay::rtc {

inline constexpr std::size_t kE2eeMediaKeyByteLength = 32;
// LiveKit key ring size; a key's index is its generation (or legacy epoch) modulo 16.
inline constexpr int kE2eeKeyringSize = 16;
// Topic of the server-origin LiveKit data packet that announces a media key rotation.
inline constexpr std::string_view kMediaKeyRotationTopic = "onesay.e2ee.rotate";
// One-shot backoff delays for a failed background refresh (1, 2, 4, 8, 16 and 30 seconds).
inline constexpr std::array<int, 6> kMediaKeyBackoffMs = {1000, 2000, 4000, 8000, 16000, 30000};
inline constexpr int kMediaKeyMaxBackoffRetries = 5;
inline constexpr std::size_t kMediaKeyMaxReceivers = 64;
inline constexpr std::size_t kMediaKeyMaxRotationNoticeBytes = 512;

// Parses an RFC 3339 / ISO-8601 timestamp (including variable-length fractional seconds
// and Z / +/-HH:MM offsets) into Unix milliseconds since epoch.
std::optional<std::int64_t> parse_iso8601_unix_ms(std::string_view raw) noexcept;

// LiveKit data filter for media key rotation notices. Accepts a packet only when it has no
// sender participant (LiveKit server RoomService.SendData delivers with none; every peer
// publishData carries one), is RELIABLE, has exactly the topic "onesay.e2ee.rotate", and
// carries 1..512 bytes. With upstream livekit/client-sdk-cpp pass
// (event.participant != nullptr, event.kind == livekit::DataPacketKind::Reliable,
//  event.topic, event.data.size()) from RoomDelegate::onUserPacketReceived.
bool is_media_key_rotation_packet(
    bool has_sender_participant,
    bool reliable,
    std::string_view topic,
    std::size_t payload_size) noexcept;

// Sink receiving validated 32-byte E2EE media keys for installation into LiveKit's key
// provider plus sender key-index activation notifications. With upstream
// livekit/client-sdk-cpp, install_media_key maps to
// E2EEManager::KeyProvider::setKey(participant_identity, key_data, key_index) and
// activate_sender_key_index maps to E2EEManager::FrameCryptor::setKeyIndex(key_index) on
// every frame cryptor whose participantIdentity() equals participant_identity. Released
// client-sdk-cpp builds abort the process in FrameCryptor::setKeyIndex (client-sdk-cpp issue
// 311, fixed by client-sdk-cpp pull request 312): a sink built against one must throw from
// activate_sender_key_index instead of calling it.
//
// The controller never calls the sink concurrently with itself. It zeroizes key_data
// immediately after install_media_key returns or throws; implementations that retain key
// bytes beyond the call must make their own copy. A OneSayError thrown by the sink keeps its
// own type and retryability; any other exception becomes a non-retryable sdk.rtc_encryption
// OneSayError (resource_state_invalid) with a fixed message. A sender key counts as installed
// only after its key index is activated, so the next refresh installs and activates it again.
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

// One-shot deferred task hook. The controller calls it with delay 0 to run a background
// refresh off the caller's thread, and with one backoff delay from kMediaKeyBackoffMs to
// retry a failed background refresh. It runs task at most once and never repeats it; the
// returned function (may be empty) cancels a task that has not started. The default runs
// each task once on its own thread after the delay.
using MediaKeyDeferFn = std::function<std::function<void()>(
    std::chrono::milliseconds delay,
    std::function<void()> task)>;

struct MediaKeyControllerConfig {
  std::string connection_id{};
  std::string room_id{};
  std::int64_t connection_generation{0};
  // One getRTCMediaKeys call. When empty, control_client or server_client is used.
  std::function<control::generated::RTCMediaKeysResource()> read{};
  std::shared_ptr<control::ControlClient> control_client{};
  std::shared_ptr<control::ServerClient> server_client{};
  std::shared_ptr<MediaKeySink> sink{};
  // Optional getter for this connection's own LiveKit identity, used only to ignore rotation
  // notices about itself on a subscribe-only connection.
  std::function<std::string()> local_identity{};
  // Called once per failure episode (non-retryable error or exhausted backoff) with an
  // sdk.rtc_encryption, Control or sink error. Installed keys stay and the Room stays connected.
  std::function<void(const control::OneSayError&)> failed{};
  MediaKeyDeferFn defer{};
};

// Join-time E2EE media keys for one RTC connection, kept current by LiveKit events only:
// - refresh() reads GET /v1/rtc/connections/{connection_id}/media-keys once and installs the
//   keys; call it at join and treat a thrown error as a failed join.
// - on_rotation_notice() takes the payload of a server-origin "onesay.e2ee.rotate" packet
//   (see is_media_key_rotation_packet) and refreshes when it names a newer key generation.
// - on_encryption_error(), on_track_subscribed() for an unknown publisher and on_reconnected()
//   refresh with bounded one-shot backoff.
// - on_local_track_published() re-applies the active sender key index to frame cryptors that
//   LiveKit created after the last refresh; it never throws: a sink failure goes to failed.
// Receivers are installed before the local sender, and the sender's active key index is
// activated once after its key is installed. There is no periodic refresh and no local clock.
// All methods are thread-safe and never block on Control except refresh(). read, the sink, failed
// and local_identity run without the controller's lock held, possibly on the background thread.
// Destroying the controller disposes it and waits for a running background refresh to return.
class MediaKeyController {
 public:
  explicit MediaKeyController(MediaKeyControllerConfig config);
  ~MediaKeyController();

  MediaKeyController(const MediaKeyController&) = delete;
  MediaKeyController& operator=(const MediaKeyController&) = delete;

  // Single-flight read and install; concurrent callers share one read. Throws the read's error,
  // the sink's OneSayError, or an sdk.rtc_encryption OneSayError (resource_state_invalid, not
  // retryable) when the response is invalid, carries no installable key, or the sink throws
  // any other exception.
  void refresh();

  void on_rotation_notice(const std::uint8_t* payload, std::size_t size);
  void on_rotation_notice(const std::vector<std::uint8_t>& payload);
  void on_encryption_error(std::string_view participant_identity = {});
  void on_track_subscribed(std::string_view publisher_identity);
  void on_reconnected();
  void on_local_track_published();
  void dispose() noexcept;

  // Key index last activated for the local sender (no key bytes).
  std::optional<int> active_sender_key_index() const;

 private:
  class Impl;
  std::shared_ptr<Impl> impl_;
};

} // namespace onesay::rtc

#endif // ONESAY_RTC_E2EE_HPP
