#include "onesay/rtc/diagnosis.hpp"

#include "onesay/control/errors.hpp"

namespace onesay::rtc {

namespace {

template <typename ClientT>
CallEndDiagnosis fetch_call_end_reason_impl(
    const ClientT& client,
    const CallEndDiagnosisRequest& request) {
  if (!request.device_id.empty()) {
    const auto resp = client.get_device_agent_call(request.device_id);
    if (resp.data.empty()) {
      CallEndDiagnosis empty_diag;
      empty_diag.room_id = request.room_id;
      return empty_diag;
    }
    const control::generated::DeviceAgentCallState* chosen = nullptr;
    if (!request.room_id.empty()) {
      for (const auto& item : resp.data) {
        if (item.room_id == request.room_id) {
          chosen = &item;
          break;
        }
      }
      if (chosen == nullptr) {
        // Explicit room_id had no match: return empty diagnosis, never a stale historical call.
        CallEndDiagnosis empty_diag;
        empty_diag.room_id = request.room_id;
        return empty_diag;
      }
    } else {
      chosen = &resp.data.front();
    }

    CallEndDiagnosis diag;
    diag.room_id = chosen->room_id;
    diag.state = chosen->state;
    if (chosen->end_reason.has_value()) {
      diag.end_reason = *chosen->end_reason;
    }
    return diag;
  }

  if (!request.connection_id.empty()) {
    const auto resp = client.get_rtc_connection(request.connection_id);
    CallEndDiagnosis diag;
    diag.connection_id = resp.data.connection_id;
    diag.room_id = resp.data.room_id;
    diag.state = resp.data.state;
    if (resp.data.revoked_at.has_value()) {
      diag.revoked_at = *resp.data.revoked_at;
      diag.end_reason = "revoked";
    }
    return diag;
  }

  throw control::OneSayError::invalid_input(
      "either device_id or connection_id must be provided to fetch_call_end_reason");
}

} // namespace

CallEndDiagnosis fetch_call_end_reason(
    const control::ControlClient& client,
    const CallEndDiagnosisRequest& request) {
  return fetch_call_end_reason_impl(client, request);
}

CallEndDiagnosis fetch_call_end_reason(
    const control::ServerClient& client,
    const CallEndDiagnosisRequest& request) {
  return fetch_call_end_reason_impl(client, request);
}

} // namespace onesay::rtc
