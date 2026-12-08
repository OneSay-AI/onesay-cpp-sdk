#pragma once
#ifndef ONESAY_RTC_LIVEKIT_BRIDGE_HPP
#define ONESAY_RTC_LIVEKIT_BRIDGE_HPP

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "onesay/control/errors.hpp"
#include "onesay/rtc/token_source.hpp"

namespace onesay::rtc {

// Non-secret outcome returned after handing OneSay pre-join material directly to an
// unmodified upstream livekit::Room instance (caller retains full ownership of room).
struct RoomConnectResult {
  std::string server_url{};
  std::string room_name{};
  std::string participant_name{};
  std::optional<AdmissionSnapshot> admission{std::nullopt};
  bool connected{true};
};

namespace detail {

struct ScopedTokenZeroizer {
  TokenResponse& response;
  ~ScopedTokenZeroizer() { response.clear_token(); }
};

} // namespace detail

// Transparent LiveKit-native composition helper for unmodified upstream livekit::Room
// (https://github.com/livekit/client-sdk-cpp):
// - Fetches pre-join credentials via TokenSource::fetch().
// - Invokes upstream lowercase room.connect(mat.server_url, mat.participant_token, options)
//   directly with zero outer timeout wrapper and zero error collapsing.
// - Immediately zeroizes mat.participant_token on return or exception.
// - Never stores, subclasses, or hides livekit::Room inside any OneSay class.
// - Caller must invoke livekit::initialize() before creating livekit::Room and
//   livekit::shutdown() after room.disconnect() and room destruction.
template <typename RoomT, typename OptionsT>
RoomConnectResult connect_livekit_room(
    RoomT& room,
    TokenSource& token_source,
    const OptionsT& options,
    std::string_view participant_name_override = {}) {
  TokenResponse mat = token_source.fetch(participant_name_override);
  detail::ScopedTokenZeroizer token_guard{mat};

  bool ok = true;
  if constexpr (std::is_void_v<decltype(room.connect(mat.server_url, mat.participant_token, options))>) {
    room.connect(mat.server_url, mat.participant_token, options);
  } else {
    ok = static_cast<bool>(room.connect(mat.server_url, mat.participant_token, options));
  }

  RoomConnectResult out;
  out.server_url = mat.server_url;
  out.room_name = mat.room_name;
  out.participant_name = mat.participant_name;
  out.admission = token_source.last_admission();
  out.connected = ok;
  return out;
}

// Convenience overload for custom Room peers exposing a 2-argument room.connect(url, token)
// with built-in default options. Note: unmodified upstream livekit::Room::connect strictly
// requires 3 arguments (url, token, options); always use the 3-argument overload with
// livekit::RoomOptions when targeting upstream livekit/client-sdk-cpp.
template <typename RoomT>
RoomConnectResult connect_livekit_room(
    RoomT& room,
    TokenSource& token_source,
    std::string_view participant_name_override = {}) {
  TokenResponse mat = token_source.fetch(participant_name_override);
  detail::ScopedTokenZeroizer token_guard{mat};

  bool ok = true;
  if constexpr (std::is_void_v<decltype(room.connect(mat.server_url, mat.participant_token))>) {
    room.connect(mat.server_url, mat.participant_token);
  } else {
    ok = static_cast<bool>(room.connect(mat.server_url, mat.participant_token));
  }

  RoomConnectResult out;
  out.server_url = mat.server_url;
  out.room_name = mat.room_name;
  out.participant_name = mat.participant_name;
  out.admission = token_source.last_admission();
  out.connected = ok;
  return out;
}

template <typename RoomT, typename OptionsT>
RoomConnectResult connect_livekit_room(
    RoomT& room,
    const std::shared_ptr<TokenSource>& token_source,
    const OptionsT& options,
    std::string_view participant_name_override = {}) {
  if (!token_source) {
    throw control::OneSayError::invalid_input("token_source must not be null");
  }
  return connect_livekit_room(room, *token_source, options, participant_name_override);
}

template <typename RoomT>
RoomConnectResult connect_livekit_room(
    RoomT& room,
    const std::shared_ptr<TokenSource>& token_source,
    std::string_view participant_name_override = {}) {
  if (!token_source) {
    throw control::OneSayError::invalid_input("token_source must not be null");
  }
  return connect_livekit_room(room, *token_source, participant_name_override);
}

} // namespace onesay::rtc

#endif // ONESAY_RTC_LIVEKIT_BRIDGE_HPP
