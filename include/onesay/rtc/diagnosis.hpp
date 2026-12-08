#pragma once
#ifndef ONESAY_RTC_DIAGNOSIS_HPP
#define ONESAY_RTC_DIAGNOSIS_HPP

#include <string>

#include "onesay/control/client.hpp"

namespace onesay::rtc {

// OneSay business termination diagnostics fetched AFTER stock livekit::Room disconnects
// (for example, budget_exceeded, consent_revoked, or delegation_revoked).
struct CallEndDiagnosis {
  std::string connection_id{};
  std::string room_id{};
  std::string state{};
  std::string end_reason{};
  std::string revoked_at{};

  bool empty() const noexcept {
    return connection_id.empty() && state.empty() && end_reason.empty() && revoked_at.empty();
  }
};

struct CallEndDiagnosisRequest {
  std::string connection_id{};
  std::string device_id{};
  std::string room_id{};
};

// Queries OneSay Control API AFTER stock livekit::Room disconnects to retrieve the authoritative
// business termination reason. When device_id and room_id are both supplied and no call entry
// matches room_id, returns an empty CallEndDiagnosis (never mis-returns an unrelated historical call).
// Call only after room.disconnect() — never poll while the room is active.
CallEndDiagnosis fetch_call_end_reason(
    const control::ControlClient& client,
    const CallEndDiagnosisRequest& request);

CallEndDiagnosis fetch_call_end_reason(
    const control::ServerClient& client,
    const CallEndDiagnosisRequest& request);

} // namespace onesay::rtc

#endif // ONESAY_RTC_DIAGNOSIS_HPP
