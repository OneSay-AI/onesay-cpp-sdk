#pragma once
#ifndef ONESAY_TEST_LIVEKIT_STUB_ROOM_H
#define ONESAY_TEST_LIVEKIT_STUB_ROOM_H

// Compile-time signature stub matching unmodified upstream github.com/livekit/client-sdk-cpp
// (main/include/livekit/room.h):
// - bool connect(const std::string& url, const std::string& token, const RoomOptions& options);
//   (strictly 3 parameters; no default RoomOptions; no uppercase Connect)
// - bool disconnect(DisconnectReason reason = DisconnectReason::ClientInitiated);
//   (lowercase disconnect; no uppercase Disconnect)

#include <map>
#include <stdexcept>
#include <string>

#include "livekit/livekit.h"
#include "livekit/room_delegate.h"

namespace livekit {

struct RoomOptions {
  bool auto_subscribe{true};
  bool dynacast{false};
};

class Room {
 public:
  Room() {
    if (!stub_initialized()) {
      throw std::logic_error("livekit::initialize() must be called before creating livekit::Room");
    }
  }

  ~Room() {
    if (!stub_initialized()) {
      // Upstream requires livekit::Room destruction before livekit::shutdown().
      destroyed_after_shutdown_ = true;
    }
  }

  void setDelegate(RoomDelegate* delegate) noexcept { delegate_ = delegate; }

  // Strictly 3 arguments, matching unmodified livekit/client-sdk-cpp Room::connect.
  bool connect(const std::string& url, const std::string& token, const RoomOptions& options) {
    last_url_ = url;
    last_token_ = token;
    last_auto_subscribe_ = options.auto_subscribe;
    connected_ = !url.empty() && !token.empty();
    ++connect_calls_;
    if (connected_ && delegate_ != nullptr) {
      delegate_->onConnectionStateChanged(*this, ConnectionStateChangedEvent{ConnectionState::Connected});
    }
    return connected_;
  }

  bool disconnect(DisconnectReason reason = DisconnectReason::ClientInitiated) {
    last_disconnect_reason_ = reason;
    const bool was_connected = connected_;
    connected_ = false;
    ++disconnect_calls_;
    if (was_connected && delegate_ != nullptr) {
      delegate_->onDisconnected(*this, DisconnectedEvent{reason});
    }
    return true;
  }

  void simulate_reconnecting() {
    if (delegate_ != nullptr) {
      delegate_->onReconnecting(*this, ReconnectingEvent{});
    }
  }

  void simulate_reconnected(const std::map<std::string, std::string>& local_attrs) {
    local_attributes_ = local_attrs;
    if (delegate_ != nullptr) {
      delegate_->onReconnected(*this, ReconnectedEvent{});
    }
  }

  void simulate_attributes_changed(
      const std::string& participant_id,
      const std::map<std::string, std::string>& all_attrs,
      const std::map<std::string, std::string>& diff_attrs) {
    if (participant_id == local_identity_) {
      local_attributes_ = all_attrs;
    }
    if (delegate_ != nullptr) {
      delegate_->onParticipantAttributesChanged(
          *this,
          ParticipantAttributesChangedEvent{participant_id, all_attrs, diff_attrs});
    }
  }

  void set_local_identity(std::string id) { local_identity_ = std::move(id); }
  const std::string& local_identity() const noexcept { return local_identity_; }
  const std::map<std::string, std::string>& local_attributes() const noexcept { return local_attributes_; }
  const std::string& last_url() const noexcept { return last_url_; }
  const std::string& last_token() const noexcept { return last_token_; }
  bool last_auto_subscribe() const noexcept { return last_auto_subscribe_; }
  int connect_calls() const noexcept { return connect_calls_; }
  int disconnect_calls() const noexcept { return disconnect_calls_; }
  DisconnectReason last_disconnect_reason() const noexcept { return last_disconnect_reason_; }

 private:
  RoomDelegate* delegate_{nullptr};
  std::string local_identity_{"local_visitor"};
  std::map<std::string, std::string> local_attributes_{};
  std::string last_url_{};
  std::string last_token_{};
  bool last_auto_subscribe_{false};
  bool connected_{false};
  int connect_calls_{0};
  int disconnect_calls_{0};
  DisconnectReason last_disconnect_reason_{DisconnectReason::UnknownReason};
  bool destroyed_after_shutdown_{false};
};

} // namespace livekit

#endif // ONESAY_TEST_LIVEKIT_STUB_ROOM_H
