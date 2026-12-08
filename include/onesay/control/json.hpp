#pragma once
#ifndef ONESAY_CONTROL_JSON_HPP
#define ONESAY_CONTROL_JSON_HPP

#include <cstddef>
#include <string>
#include <string_view>

#include "onesay/control/generated/generated_models.hpp"

namespace onesay::control {

inline constexpr std::size_t kMaxJsonDepth = 64;

// Validates that bytes form strictly valid UTF-8 (no overlong encodings, lone surrogates, or > U+10FFFF).
bool is_valid_utf8(std::string_view input) noexcept;

// Strict RFC 8259 UTF-8 JSON parser producing generated::JsonValue.
// Throws OneSayError (invalid_input) on malformed syntax, invalid UTF-8, unpaired surrogates,
// trailing garbage, or nesting depth > kMaxJsonDepth.
generated::JsonValue parse_json(std::string_view input);

// Compact RFC 8259 UTF-8 JSON serializer for generated::JsonValue.
std::string dump_json(const generated::JsonValue& value);

// DTO serialization helpers (to JsonValue / JSON string).
generated::JsonValue to_json(const generated::VisitorContentConsentDecisionInput& v);
generated::JsonValue to_json(const generated::AgentCallJoinRequest& v);
generated::JsonValue to_json(const generated::VisitorConsentRequest& v);
generated::JsonValue to_json(const generated::VisitorConsentWithdrawRequest& v);
generated::JsonValue to_json(const generated::RTCConnectionAgentOptions& v);
generated::JsonValue to_json(const generated::RTCConnectionCreateRequest& v);
generated::JsonValue to_json(const generated::DeviceAgentCallStartRequest& v);
generated::JsonValue to_json(const generated::DevicePairingStartRequest& v);
generated::JsonValue to_json(const generated::DevicePairingPollRequest& v);
generated::JsonValue to_json(const generated::DevicePairingConfirmRequest& v);
generated::JsonValue to_json(const generated::DeviceProvisioningExchangeRequest& v);
generated::JsonValue to_json(const generated::OneSayErrorDetail& v);
generated::JsonValue to_json(const generated::OneSayErrorEnvelope& v);

// DTO deserialization helpers from generated::JsonValue (throws OneSayError on schema mismatch).
generated::OneSayErrorDetail error_detail_from_json(const generated::JsonValue& v);
generated::OneSayErrorEnvelope error_envelope_from_json(const generated::JsonValue& v);
generated::RTCConnectionMaterial rtc_connection_material_from_json(const generated::JsonValue& v);
generated::RTCConnectionCapabilities rtc_connection_capabilities_from_json(const generated::JsonValue& v);
generated::RTCPublicationBindingMaterial rtc_publication_binding_material_from_json(const generated::JsonValue& v);
generated::RTCMicrophonePublication rtc_microphone_publication_from_json(const generated::JsonValue& v);
generated::AgentCallJoinResource agent_call_join_resource_from_json(const generated::JsonValue& v);
generated::AgentCallJoinResponse agent_call_join_response_from_json(const generated::JsonValue& v);
generated::VisitorContentConsentResource visitor_content_consent_resource_from_json(const generated::JsonValue& v);
generated::VisitorConsentResponse visitor_consent_response_from_json(const generated::JsonValue& v);
generated::RTCConnectionResource rtc_connection_resource_from_json(const generated::JsonValue& v);
generated::RTCConnectionResponse rtc_connection_response_from_json(const generated::JsonValue& v);
generated::RTCConnectionAdmissionResource rtc_connection_admission_resource_from_json(const generated::JsonValue& v);
generated::RTCConnectionCreateResponse rtc_connection_create_response_from_json(const generated::JsonValue& v);
generated::RTCRoomPreparationAcceptedResource rtc_room_preparation_accepted_resource_from_json(const generated::JsonValue& v);
generated::RTCRoomPreparationAcceptedResponse rtc_room_preparation_accepted_response_from_json(const generated::JsonValue& v);
generated::RTCPublicationAdmissionResource rtc_publication_admission_resource_from_json(const generated::JsonValue& v);
generated::RTCMediaKeyEntry rtc_media_key_entry_from_json(const generated::JsonValue& v);
generated::RTCMediaKeySender rtc_media_key_sender_from_json(const generated::JsonValue& v);
generated::RTCMediaKeyReceiver rtc_media_key_receiver_from_json(const generated::JsonValue& v);
generated::RTCMediaKeysResource rtc_media_keys_resource_from_json(const generated::JsonValue& v);
generated::RTCMediaKeysResponse rtc_media_keys_response_from_json(const generated::JsonValue& v);
generated::DeviceAgentCallResource device_agent_call_resource_from_json(const generated::JsonValue& v);
generated::DeviceAgentCallResponse device_agent_call_response_from_json(const generated::JsonValue& v);
generated::DeviceAgentCallState device_agent_call_state_from_json(const generated::JsonValue& v);
generated::DeviceAgentCallListResponse device_agent_call_list_response_from_json(const generated::JsonValue& v);
generated::DeviceSummary device_summary_from_json(const generated::JsonValue& v);
generated::DeviceListResponse device_list_response_from_json(const generated::JsonValue& v);
generated::MyDeviceSummary my_device_summary_from_json(const generated::JsonValue& v);
generated::MyDeviceListResponse my_device_list_response_from_json(const generated::JsonValue& v);
generated::DevicePairingWorkspaceSummary device_pairing_workspace_summary_from_json(const generated::JsonValue& v);
generated::DevicePairingLookupResource device_pairing_lookup_resource_from_json(const generated::JsonValue& v);
generated::DevicePairingLookupResponse device_pairing_lookup_response_from_json(const generated::JsonValue& v);
generated::DevicePairingClaimResource device_pairing_claim_resource_from_json(const generated::JsonValue& v);
generated::DevicePairingConfirmResponse device_pairing_confirm_response_from_json(const generated::JsonValue& v);
generated::DevicePairingSessionResource device_pairing_session_resource_from_json(const generated::JsonValue& v);
generated::DevicePairingStartResponse device_pairing_start_response_from_json(const generated::JsonValue& v);
generated::DevicePairingPollResource device_pairing_poll_resource_from_json(const generated::JsonValue& v);
generated::DevicePairingPollResponse device_pairing_poll_response_from_json(const generated::JsonValue& v);

} // namespace onesay::control

#endif // ONESAY_CONTROL_JSON_HPP
