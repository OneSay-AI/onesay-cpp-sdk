#pragma once
#ifndef ONESAY_TEST_LIVEKIT_STUB_ROOM_DELEGATE_H
#define ONESAY_TEST_LIVEKIT_STUB_ROOM_DELEGATE_H

// Compile-time signature stub matching unmodified upstream github.com/livekit/client-sdk-cpp
// (main/include/livekit/room_delegate.h) lowerCamelCase RoomDelegate callbacks.

#include <map>
#include <string>

namespace livekit {

class Room;

enum class ConnectionState {
  Disconnected = 0,
  Connected = 1,
  Reconnecting = 2,
};

enum class DisconnectReason {
  UnknownReason = 0,
  ClientInitiated = 1,
  DuplicateIdentity = 2,
  ServerShutdown = 3,
  ParticipantRemoved = 4,
  RoomDeleted = 5,
};

struct ConnectionStateChangedEvent {
  ConnectionState state{ConnectionState::Disconnected};
};

struct ReconnectingEvent {};
struct ReconnectedEvent {};

struct DisconnectedEvent {
  DisconnectReason reason{DisconnectReason::UnknownReason};
};

struct ParticipantAttributesChangedEvent {
  std::string participant_identity{};
  std::map<std::string, std::string> participant_attributes{};
  std::map<std::string, std::string> changed_attributes{};
};

class RoomDelegate {
 public:
  virtual ~RoomDelegate() = default;
  virtual void onConnectionStateChanged(Room&, const ConnectionStateChangedEvent&) {}
  virtual void onReconnecting(Room&, const ReconnectingEvent&) {}
  virtual void onReconnected(Room&, const ReconnectedEvent&) {}
  virtual void onParticipantAttributesChanged(Room&, const ParticipantAttributesChangedEvent&) {}
  virtual void onDisconnected(Room&, const DisconnectedEvent&) {}
};

} // namespace livekit

#endif // ONESAY_TEST_LIVEKIT_STUB_ROOM_DELEGATE_H
