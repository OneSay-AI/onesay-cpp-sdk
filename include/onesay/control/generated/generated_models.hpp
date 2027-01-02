// Code generated from OneSay canonical specs (SHA-256: 9417de6b5e4311d7667d331896ac78749397d12675e1042b6b6a1b5496c6dbea). DO NOT EDIT.
#pragma once
#ifndef ONESAY_CONTROL_GENERATED_MODELS_HPP
#define ONESAY_CONTROL_GENERATED_MODELS_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace onesay::control::generated {

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue>;

class JsonArrayBox {
 public:
  JsonArrayBox();
  explicit JsonArrayBox(JsonArray items);
  JsonArrayBox(const JsonArrayBox& other);
  JsonArrayBox(JsonArrayBox&& other) noexcept;
  JsonArrayBox& operator=(const JsonArrayBox& other);
  JsonArrayBox& operator=(JsonArrayBox&& other) noexcept;
  ~JsonArrayBox();

  const JsonArray& get() const noexcept;
  JsonArray& get();
  bool operator==(const JsonArrayBox& other) const;
  bool operator!=(const JsonArrayBox& other) const;

 private:
  JsonArray* ptr_{nullptr};
};

class JsonObjectBox {
 public:
  JsonObjectBox();
  explicit JsonObjectBox(JsonObject entries);
  JsonObjectBox(const JsonObjectBox& other);
  JsonObjectBox(JsonObjectBox&& other) noexcept;
  JsonObjectBox& operator=(const JsonObjectBox& other);
  JsonObjectBox& operator=(JsonObjectBox&& other) noexcept;
  ~JsonObjectBox();

  const JsonObject& get() const noexcept;
  JsonObject& get();
  bool operator==(const JsonObjectBox& other) const;
  bool operator!=(const JsonObjectBox& other) const;

 private:
  JsonObject* ptr_{nullptr};
};

struct JsonValue {
  using Array = JsonArray;
  using Object = JsonObject;
  using Storage = std::variant<std::nullptr_t, bool, std::int64_t, double, std::string, JsonArrayBox, JsonObjectBox>;

  Storage value{nullptr};

  JsonValue() = default;
  JsonValue(std::nullptr_t) : value(nullptr) {}
  JsonValue(bool v) : value(v) {}
  JsonValue(std::int32_t v) : value(static_cast<std::int64_t>(v)) {}
  JsonValue(std::int64_t v) : value(v) {}
  JsonValue(double v) : value(v) {}
  JsonValue(std::string v) : value(std::move(v)) {}
  JsonValue(const char* v) : value(std::string(v)) {}
  JsonValue(Array v);
  JsonValue(Object v);
};

inline bool operator==(const JsonValue& lhs, const JsonValue& rhs) {
  return lhs.value == rhs.value;
}

inline bool operator!=(const JsonValue& lhs, const JsonValue& rhs) {
  return !(lhs == rhs);
}

inline JsonArrayBox::JsonArrayBox() : ptr_(new JsonArray()) {}
inline JsonArrayBox::JsonArrayBox(JsonArray items) : ptr_(new JsonArray(std::move(items))) {}
inline JsonArrayBox::JsonArrayBox(const JsonArrayBox& other) : ptr_(other.ptr_ ? new JsonArray(*other.ptr_) : nullptr) {}
inline JsonArrayBox::JsonArrayBox(JsonArrayBox&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
inline JsonArrayBox& JsonArrayBox::operator=(const JsonArrayBox& other) {
  if (this != &other) {
    JsonArray* next = other.ptr_ ? new JsonArray(*other.ptr_) : nullptr;
    delete ptr_;
    ptr_ = next;
  }
  return *this;
}
inline JsonArrayBox& JsonArrayBox::operator=(JsonArrayBox&& other) noexcept {
  if (this != &other) {
    delete ptr_;
    ptr_ = other.ptr_;
    other.ptr_ = nullptr;
  }
  return *this;
}
inline JsonArrayBox::~JsonArrayBox() { delete ptr_; }
inline const JsonArray& JsonArrayBox::get() const noexcept {
  static const JsonArray kEmpty;
  return ptr_ ? *ptr_ : kEmpty;
}
inline JsonArray& JsonArrayBox::get() {
  if (!ptr_) ptr_ = new JsonArray();
  return *ptr_;
}
inline bool JsonArrayBox::operator==(const JsonArrayBox& other) const { return get() == other.get(); }
inline bool JsonArrayBox::operator!=(const JsonArrayBox& other) const { return !(*this == other); }

inline JsonObjectBox::JsonObjectBox() : ptr_(new JsonObject()) {}
inline JsonObjectBox::JsonObjectBox(JsonObject entries) : ptr_(new JsonObject(std::move(entries))) {}
inline JsonObjectBox::JsonObjectBox(const JsonObjectBox& other) : ptr_(other.ptr_ ? new JsonObject(*other.ptr_) : nullptr) {}
inline JsonObjectBox::JsonObjectBox(JsonObjectBox&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }
inline JsonObjectBox& JsonObjectBox::operator=(const JsonObjectBox& other) {
  if (this != &other) {
    JsonObject* next = other.ptr_ ? new JsonObject(*other.ptr_) : nullptr;
    delete ptr_;
    ptr_ = next;
  }
  return *this;
}
inline JsonObjectBox& JsonObjectBox::operator=(JsonObjectBox&& other) noexcept {
  if (this != &other) {
    delete ptr_;
    ptr_ = other.ptr_;
    other.ptr_ = nullptr;
  }
  return *this;
}
inline JsonObjectBox::~JsonObjectBox() { delete ptr_; }
inline const JsonObject& JsonObjectBox::get() const noexcept {
  static const JsonObject kEmpty;
  return ptr_ ? *ptr_ : kEmpty;
}
inline JsonObject& JsonObjectBox::get() {
  if (!ptr_) ptr_ = new JsonObject();
  return *ptr_;
}
inline bool JsonObjectBox::operator==(const JsonObjectBox& other) const { return get() == other.get(); }
inline bool JsonObjectBox::operator!=(const JsonObjectBox& other) const { return !(*this == other); }

inline JsonValue::JsonValue(Array v) : value(JsonArrayBox(std::move(v))) {}
inline JsonValue::JsonValue(Object v) : value(JsonObjectBox(std::move(v))) {}

// Source schema: VisitorContentConsentResource.properties.state
enum class VisitorContentConsentState {
  Granted,
  Denied,
  Withdrawn
};

inline constexpr std::string_view to_wire_value(VisitorContentConsentState value) noexcept {
  switch (value) {
    case VisitorContentConsentState::Granted: return "granted";
    case VisitorContentConsentState::Denied: return "denied";
    case VisitorContentConsentState::Withdrawn: return "withdrawn";
  }
  return "granted";
}

inline VisitorContentConsentState visitor_content_consent_state_from_wire_value(std::string_view wire_value) {
  if (wire_value == "granted") return VisitorContentConsentState::Granted;
  if (wire_value == "denied") return VisitorContentConsentState::Denied;
  if (wire_value == "withdrawn") return VisitorContentConsentState::Withdrawn;
  throw std::invalid_argument("Unknown VisitorContentConsentState wire value: " + std::string(wire_value));
}

// Source schema: ErrorEnvelope.properties.error
struct OneSayErrorDetail {
  static constexpr std::array<std::string_view, 6> kWireFields = {"code", "message", "type", "request_id", "retryable", "details"};

  std::string code{};
  std::string message{};
  std::string type{};
  std::string request_id{};
  bool retryable{};
  std::optional<JsonObject> details{std::nullopt};

  bool operator==(const OneSayErrorDetail& other) const {
    return code == other.code
        && message == other.message
        && type == other.type
        && request_id == other.request_id
        && retryable == other.retryable
        && details == other.details;
  }

  bool operator!=(const OneSayErrorDetail& other) const {
    return !(*this == other);
  }
};

// Source schema: ErrorEnvelope
struct OneSayErrorEnvelope {
  static constexpr std::array<std::string_view, 1> kWireFields = {"error"};

  OneSayErrorDetail error{};

  bool operator==(const OneSayErrorEnvelope& other) const {
    return error == other.error;
  }

  bool operator!=(const OneSayErrorEnvelope& other) const {
    return !(*this == other);
  }
};

// Source schema: VisitorContentConsentDecisionInput
struct VisitorContentConsentDecisionInput {
  static constexpr std::array<std::string_view, 2> kWireFields = {"decision", "notice_version"};

  std::string decision{};
  std::optional<std::string> notice_version{std::nullopt};

  bool operator==(const VisitorContentConsentDecisionInput& other) const {
    return decision == other.decision
        && notice_version == other.notice_version;
  }

  bool operator!=(const VisitorContentConsentDecisionInput& other) const {
    return !(*this == other);
  }
};

// Source schema: JoinAgentCallRequest
struct AgentCallJoinRequest {
  static constexpr std::array<std::string_view, 4> kWireFields = {"join_secret", "display_name", "rejoin_secret", "visitor_content_consent"};

  std::string join_secret{};
  std::string display_name{};
  std::optional<std::string> rejoin_secret{std::nullopt};
  std::optional<VisitorContentConsentDecisionInput> visitor_content_consent{std::nullopt};

  bool operator==(const AgentCallJoinRequest& other) const {
    return join_secret == other.join_secret
        && display_name == other.display_name
        && rejoin_secret == other.rejoin_secret
        && visitor_content_consent == other.visitor_content_consent;
  }

  bool operator!=(const AgentCallJoinRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCConnectionMaterial
struct RTCConnectionMaterial {
  static constexpr std::array<std::string_view, 4> kWireFields = {"type", "server_url", "access_token", "expires_at"};

  std::string type{};
  std::string server_url{};
  std::string access_token{};
  std::string expires_at{};

  bool operator==(const RTCConnectionMaterial& other) const {
    return type == other.type
        && server_url == other.server_url
        && access_token == other.access_token
        && expires_at == other.expires_at;
  }

  bool operator!=(const RTCConnectionMaterial& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCConnectionCapabilities
struct RTCConnectionCapabilities {
  static constexpr std::array<std::string_view, 4> kWireFields = {"audio", "data_packets", "data_tracks", "e2ee"};

  bool audio{};
  bool data_packets{};
  bool data_tracks{};
  bool e2ee{};

  bool operator==(const RTCConnectionCapabilities& other) const {
    return audio == other.audio
        && data_packets == other.data_packets
        && data_tracks == other.data_tracks
        && e2ee == other.e2ee;
  }

  bool operator!=(const RTCConnectionCapabilities& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCPublicationBindingMaterial
struct RTCPublicationBindingMaterial {
  static constexpr std::array<std::string_view, 3> kWireFields = {"type", "bind_handle", "expires_at"};

  std::string type{};
  std::string bind_handle{};
  std::string expires_at{};

  bool operator==(const RTCPublicationBindingMaterial& other) const {
    return type == other.type
        && bind_handle == other.bind_handle
        && expires_at == other.expires_at;
  }

  bool operator!=(const RTCPublicationBindingMaterial& other) const {
    return !(*this == other);
  }
};

// Source schema: AgentCallJoinResource.properties.microphone_publication
struct RTCMicrophonePublication {
  static constexpr std::array<std::string_view, 2> kWireFields = {"publication_id", "binding_material"};

  std::string publication_id{};
  RTCPublicationBindingMaterial binding_material{};

  bool operator==(const RTCMicrophonePublication& other) const {
    return publication_id == other.publication_id
        && binding_material == other.binding_material;
  }

  bool operator!=(const RTCMicrophonePublication& other) const {
    return !(*this == other);
  }
};

// Source schema: AgentCallJoinResource
struct AgentCallJoinResource {
  static constexpr std::array<std::string_view, 15> kWireFields = {"agent_call_link_id", "connection_id", "room_id", "participant_id", "service_kind", "connection_generation", "state", "expires_at", "revoked_at", "connection_material", "capabilities", "microphone_publication", "rejoin_secret", "content_consent_state", "content_consent_epoch"};

  std::string agent_call_link_id{};
  std::string connection_id{};
  std::string room_id{};
  std::string participant_id{};
  std::string service_kind{};
  std::int64_t connection_generation{};
  std::string state{};
  std::string expires_at{};
  std::optional<std::string> revoked_at{std::nullopt};
  RTCConnectionMaterial connection_material{};
  RTCConnectionCapabilities capabilities{};
  RTCMicrophonePublication microphone_publication{};
  std::optional<std::string> rejoin_secret{std::nullopt};
  std::optional<VisitorContentConsentState> content_consent_state{std::nullopt};
  std::optional<std::int64_t> content_consent_epoch{std::nullopt};

  bool operator==(const AgentCallJoinResource& other) const {
    return agent_call_link_id == other.agent_call_link_id
        && connection_id == other.connection_id
        && room_id == other.room_id
        && participant_id == other.participant_id
        && service_kind == other.service_kind
        && connection_generation == other.connection_generation
        && state == other.state
        && expires_at == other.expires_at
        && revoked_at == other.revoked_at
        && connection_material == other.connection_material
        && capabilities == other.capabilities
        && microphone_publication == other.microphone_publication
        && rejoin_secret == other.rejoin_secret
        && content_consent_state == other.content_consent_state
        && content_consent_epoch == other.content_consent_epoch;
  }

  bool operator!=(const AgentCallJoinResource& other) const {
    return !(*this == other);
  }
};

// Source schema: AgentCallJoinResponse
struct AgentCallJoinResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  AgentCallJoinResource data{};

  bool operator==(const AgentCallJoinResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const AgentCallJoinResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: SeatSecretGrantVisitorContentConsentRequest
struct VisitorConsentRequest {
  static constexpr std::array<std::string_view, 3> kWireFields = {"join_secret", "rejoin_secret", "notice_version"};

  std::string join_secret{};
  std::string rejoin_secret{};
  std::optional<std::string> notice_version{std::nullopt};

  bool operator==(const VisitorConsentRequest& other) const {
    return join_secret == other.join_secret
        && rejoin_secret == other.rejoin_secret
        && notice_version == other.notice_version;
  }

  bool operator!=(const VisitorConsentRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: SeatSecretWithdrawVisitorContentConsentRequest
struct VisitorConsentWithdrawRequest {
  static constexpr std::array<std::string_view, 2> kWireFields = {"join_secret", "rejoin_secret"};

  std::string join_secret{};
  std::string rejoin_secret{};

  bool operator==(const VisitorConsentWithdrawRequest& other) const {
    return join_secret == other.join_secret
        && rejoin_secret == other.rejoin_secret;
  }

  bool operator!=(const VisitorConsentWithdrawRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: VisitorContentConsentResource
struct VisitorContentConsentResource {
  static constexpr std::array<std::string_view, 10> kWireFields = {"visitor_content_consent_id", "room_id", "agent_call_link_id", "purpose", "state", "consent_epoch", "notice_version", "granted_at", "withdrawn_at", "updated_at"};

  std::string visitor_content_consent_id{};
  std::string room_id{};
  std::optional<std::string> agent_call_link_id{std::nullopt};
  std::string purpose{};
  VisitorContentConsentState state{VisitorContentConsentState::Granted};
  std::int64_t consent_epoch{};
  std::optional<std::string> notice_version{std::nullopt};
  std::optional<std::string> granted_at{std::nullopt};
  std::optional<std::string> withdrawn_at{std::nullopt};
  std::string updated_at{};

  bool operator==(const VisitorContentConsentResource& other) const {
    return visitor_content_consent_id == other.visitor_content_consent_id
        && room_id == other.room_id
        && agent_call_link_id == other.agent_call_link_id
        && purpose == other.purpose
        && state == other.state
        && consent_epoch == other.consent_epoch
        && notice_version == other.notice_version
        && granted_at == other.granted_at
        && withdrawn_at == other.withdrawn_at
        && updated_at == other.updated_at;
  }

  bool operator!=(const VisitorContentConsentResource& other) const {
    return !(*this == other);
  }
};

// Source schema: VisitorContentConsentResponse
struct VisitorConsentResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  VisitorContentConsentResource data{};

  bool operator==(const VisitorConsentResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const VisitorConsentResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: RtcConnectionCreateInput.properties.agent
struct RTCConnectionAgentOptions {
  static constexpr std::array<std::string_view, 1> kWireFields = {"mode"};

  std::string mode{};

  bool operator==(const RTCConnectionAgentOptions& other) const {
    return mode == other.mode;
  }

  bool operator!=(const RTCConnectionAgentOptions& other) const {
    return !(*this == other);
  }
};

// Source schema: RtcConnectionCreateInput
struct RTCConnectionCreateRequest {
  static constexpr std::array<std::string_view, 5> kWireFields = {"room_id", "app_session_id", "media_encryption", "microphone_source_id", "agent"};

  std::string room_id{};
  std::string app_session_id{};
  std::optional<std::string> media_encryption{std::nullopt};
  std::optional<std::string> microphone_source_id{std::nullopt};
  std::optional<RTCConnectionAgentOptions> agent{std::nullopt};

  bool operator==(const RTCConnectionCreateRequest& other) const {
    return room_id == other.room_id
        && app_session_id == other.app_session_id
        && media_encryption == other.media_encryption
        && microphone_source_id == other.microphone_source_id
        && agent == other.agent;
  }

  bool operator!=(const RTCConnectionCreateRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCConnectionResource
struct RTCConnectionResource {
  static constexpr std::array<std::string_view, 9> kWireFields = {"connection_id", "room_id", "participant_id", "app_session_id", "service_kind", "connection_generation", "state", "expires_at", "revoked_at"};

  std::string connection_id{};
  std::string room_id{};
  std::string participant_id{};
  std::string app_session_id{};
  std::string service_kind{};
  std::int64_t connection_generation{};
  std::string state{};
  std::string expires_at{};
  std::optional<std::string> revoked_at{std::nullopt};

  bool operator==(const RTCConnectionResource& other) const {
    return connection_id == other.connection_id
        && room_id == other.room_id
        && participant_id == other.participant_id
        && app_session_id == other.app_session_id
        && service_kind == other.service_kind
        && connection_generation == other.connection_generation
        && state == other.state
        && expires_at == other.expires_at
        && revoked_at == other.revoked_at;
  }

  bool operator!=(const RTCConnectionResource& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCConnectionResponse
struct RTCConnectionResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  RTCConnectionResource data{};

  bool operator==(const RTCConnectionResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const RTCConnectionResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCConnectionAdmissionResource
struct RTCConnectionAdmissionResource {
  static constexpr std::array<std::string_view, 13> kWireFields = {"connection_id", "room_id", "participant_id", "app_session_id", "service_kind", "connection_generation", "state", "expires_at", "revoked_at", "connection_material", "capabilities", "microphone_publication", "agent_execution_id"};

  std::string connection_id{};
  std::string room_id{};
  std::string participant_id{};
  std::string app_session_id{};
  std::string service_kind{};
  std::int64_t connection_generation{};
  std::string state{};
  std::string expires_at{};
  std::optional<std::string> revoked_at{std::nullopt};
  RTCConnectionMaterial connection_material{};
  RTCConnectionCapabilities capabilities{};
  std::optional<RTCMicrophonePublication> microphone_publication{std::nullopt};
  std::optional<std::string> agent_execution_id{std::nullopt};

  bool operator==(const RTCConnectionAdmissionResource& other) const {
    return connection_id == other.connection_id
        && room_id == other.room_id
        && participant_id == other.participant_id
        && app_session_id == other.app_session_id
        && service_kind == other.service_kind
        && connection_generation == other.connection_generation
        && state == other.state
        && expires_at == other.expires_at
        && revoked_at == other.revoked_at
        && connection_material == other.connection_material
        && capabilities == other.capabilities
        && microphone_publication == other.microphone_publication
        && agent_execution_id == other.agent_execution_id;
  }

  bool operator!=(const RTCConnectionAdmissionResource& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCConnectionAdmissionResponse
struct RTCConnectionCreateResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  RTCConnectionAdmissionResource data{};

  bool operator==(const RTCConnectionCreateResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const RTCConnectionCreateResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCRoomPreparationAcceptedResource
struct RTCRoomPreparationAcceptedResource {
  static constexpr std::array<std::string_view, 3> kWireFields = {"room_id", "state", "retry_after_ms"};

  std::string room_id{};
  std::string state{};
  std::int32_t retry_after_ms{};

  bool operator==(const RTCRoomPreparationAcceptedResource& other) const {
    return room_id == other.room_id
        && state == other.state
        && retry_after_ms == other.retry_after_ms;
  }

  bool operator!=(const RTCRoomPreparationAcceptedResource& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCRoomPreparationAcceptedResponse
struct RTCRoomPreparationAcceptedResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  RTCRoomPreparationAcceptedResource data{};

  bool operator==(const RTCRoomPreparationAcceptedResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const RTCRoomPreparationAcceptedResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCPublicationAdmissionResource
struct RTCPublicationAdmissionResource {
  static constexpr std::array<std::string_view, 17> kWireFields = {"publication_id", "signal_id", "room_id", "participant_id", "source_id", "connection_id", "connection_generation", "publication_generation", "profile", "media_direction", "desired_state", "state", "authority_expires_at", "requested_end_at", "started_at", "ended_at", "binding_material"};

  std::string publication_id{};
  std::string signal_id{};
  std::string room_id{};
  std::string participant_id{};
  std::string source_id{};
  std::string connection_id{};
  std::int64_t connection_generation{};
  std::int64_t publication_generation{};
  std::string profile{};
  std::string media_direction{};
  std::string desired_state{};
  std::string state{};
  std::string authority_expires_at{};
  std::optional<std::string> requested_end_at{std::nullopt};
  std::optional<std::string> started_at{std::nullopt};
  std::optional<std::string> ended_at{std::nullopt};
  RTCPublicationBindingMaterial binding_material{};

  bool operator==(const RTCPublicationAdmissionResource& other) const {
    return publication_id == other.publication_id
        && signal_id == other.signal_id
        && room_id == other.room_id
        && participant_id == other.participant_id
        && source_id == other.source_id
        && connection_id == other.connection_id
        && connection_generation == other.connection_generation
        && publication_generation == other.publication_generation
        && profile == other.profile
        && media_direction == other.media_direction
        && desired_state == other.desired_state
        && state == other.state
        && authority_expires_at == other.authority_expires_at
        && requested_end_at == other.requested_end_at
        && started_at == other.started_at
        && ended_at == other.ended_at
        && binding_material == other.binding_material;
  }

  bool operator!=(const RTCPublicationAdmissionResource& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCMediaKeyEpoch
struct RTCMediaKeyEntry {
  static constexpr std::array<std::string_view, 5> kWireFields = {"epoch", "key_index", "starts_at", "ends_at", "key"};

  std::int64_t epoch{};
  std::int32_t key_index{};
  std::string starts_at{};
  std::string ends_at{};
  std::string key{};

  bool operator==(const RTCMediaKeyEntry& other) const {
    return epoch == other.epoch
        && key_index == other.key_index
        && starts_at == other.starts_at
        && ends_at == other.ends_at
        && key == other.key;
  }

  bool operator!=(const RTCMediaKeyEntry& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCMediaKeyGeneration
struct RTCMediaKeyGeneration {
  static constexpr std::array<std::string_view, 3> kWireFields = {"key_generation", "key_index", "key"};

  std::int64_t key_generation{};
  std::int32_t key_index{};
  std::string key{};

  bool operator==(const RTCMediaKeyGeneration& other) const {
    return key_generation == other.key_generation
        && key_index == other.key_index
        && key == other.key;
  }

  bool operator!=(const RTCMediaKeyGeneration& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCMediaKeySender
struct RTCMediaKeySender {
  static constexpr std::array<std::string_view, 3> kWireFields = {"publisher_identity", "keys", "current_key"};

  std::string publisher_identity{};
  std::optional<std::vector<RTCMediaKeyEntry>> keys{std::nullopt};
  std::optional<RTCMediaKeyGeneration> current_key{std::nullopt};

  bool operator==(const RTCMediaKeySender& other) const {
    return publisher_identity == other.publisher_identity
        && keys == other.keys
        && current_key == other.current_key;
  }

  bool operator!=(const RTCMediaKeySender& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCMediaKeyReceiver
struct RTCMediaKeyReceiver {
  static constexpr std::array<std::string_view, 4> kWireFields = {"publication_id", "publisher_identity", "keys", "current_key"};

  std::optional<std::string> publication_id{std::nullopt};
  std::string publisher_identity{};
  std::optional<std::vector<RTCMediaKeyEntry>> keys{std::nullopt};
  std::optional<RTCMediaKeyGeneration> current_key{std::nullopt};

  bool operator==(const RTCMediaKeyReceiver& other) const {
    return publication_id == other.publication_id
        && publisher_identity == other.publisher_identity
        && keys == other.keys
        && current_key == other.current_key;
  }

  bool operator!=(const RTCMediaKeyReceiver& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCMediaKeysResource
struct RTCMediaKeysResource {
  static constexpr std::array<std::string_view, 9> kWireFields = {"connection_id", "connection_generation", "media_encryption", "key_model", "root_version", "issued_at", "expires_at", "sender", "receivers"};

  std::string connection_id{};
  std::int64_t connection_generation{};
  std::string media_encryption{};
  std::optional<std::string> key_model{std::nullopt};
  std::string root_version{};
  std::string issued_at{};
  std::optional<std::string> expires_at{std::nullopt};
  std::optional<RTCMediaKeySender> sender{std::nullopt};
  std::vector<RTCMediaKeyReceiver> receivers{};

  bool operator==(const RTCMediaKeysResource& other) const {
    return connection_id == other.connection_id
        && connection_generation == other.connection_generation
        && media_encryption == other.media_encryption
        && key_model == other.key_model
        && root_version == other.root_version
        && issued_at == other.issued_at
        && expires_at == other.expires_at
        && sender == other.sender
        && receivers == other.receivers;
  }

  bool operator!=(const RTCMediaKeysResource& other) const {
    return !(*this == other);
  }
};

// Source schema: RTCMediaKeysResponse
struct RTCMediaKeysResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  RTCMediaKeysResource data{};

  bool operator==(const RTCMediaKeysResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const RTCMediaKeysResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: StartDeviceAgentCallRequest
struct DeviceAgentCallStartRequest {
  static constexpr std::array<std::string_view, 2> kWireFields = {"agent_profile", "source_id"};

  std::string agent_profile{};
  std::optional<std::string> source_id{std::nullopt};

  bool operator==(const DeviceAgentCallStartRequest& other) const {
    return agent_profile == other.agent_profile
        && source_id == other.source_id;
  }

  bool operator!=(const DeviceAgentCallStartRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceAgentCallResponse.properties.data
struct DeviceAgentCallResource {
  static constexpr std::array<std::string_view, 4> kWireFields = {"room_id", "app_session_id", "connection", "publication"};

  std::string room_id{};
  std::string app_session_id{};
  RTCConnectionAdmissionResource connection{};
  RTCPublicationAdmissionResource publication{};

  bool operator==(const DeviceAgentCallResource& other) const {
    return room_id == other.room_id
        && app_session_id == other.app_session_id
        && connection == other.connection
        && publication == other.publication;
  }

  bool operator!=(const DeviceAgentCallResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceAgentCallResponse
struct DeviceAgentCallResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DeviceAgentCallResource data{};

  bool operator==(const DeviceAgentCallResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DeviceAgentCallResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceAgentCallState
struct DeviceAgentCallState {
  static constexpr std::array<std::string_view, 4> kWireFields = {"id", "state", "room_id", "end_reason"};

  std::string id{};
  std::string state{};
  std::string room_id{};
  std::optional<std::string> end_reason{std::nullopt};

  bool operator==(const DeviceAgentCallState& other) const {
    return id == other.id
        && state == other.state
        && room_id == other.room_id
        && end_reason == other.end_reason;
  }

  bool operator!=(const DeviceAgentCallState& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceAgentCallListResponse
struct DeviceAgentCallListResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  std::vector<DeviceAgentCallState> data{};

  bool operator==(const DeviceAgentCallListResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DeviceAgentCallListResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceResource
struct DeviceSummary {
  static constexpr std::array<std::string_view, 16> kWireFields = {"id", "project_id", "environment_id", "application_id", "name", "model", "status", "firmware_version", "sdk_version", "metadata", "created_at", "updated_at", "last_seen_at", "revoked_at", "call_setup", "last_firmware_update"};

  std::string id{};
  std::string project_id{};
  std::string environment_id{};
  std::string application_id{};
  std::string name{};
  std::string model{};
  std::string status{};
  std::string firmware_version{};
  std::string sdk_version{};
  std::map<std::string, std::string> metadata{};
  std::string created_at{};
  std::string updated_at{};
  std::optional<std::string> last_seen_at{std::nullopt};
  std::optional<std::string> revoked_at{std::nullopt};
  std::optional<JsonObject> call_setup{std::nullopt};
  std::optional<JsonObject> last_firmware_update{std::nullopt};

  bool operator==(const DeviceSummary& other) const {
    return id == other.id
        && project_id == other.project_id
        && environment_id == other.environment_id
        && application_id == other.application_id
        && name == other.name
        && model == other.model
        && status == other.status
        && firmware_version == other.firmware_version
        && sdk_version == other.sdk_version
        && metadata == other.metadata
        && created_at == other.created_at
        && updated_at == other.updated_at
        && last_seen_at == other.last_seen_at
        && revoked_at == other.revoked_at
        && call_setup == other.call_setup
        && last_firmware_update == other.last_firmware_update;
  }

  bool operator!=(const DeviceSummary& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePageEnvelope
struct DeviceListResponse {
  static constexpr std::array<std::string_view, 3> kWireFields = {"data", "next_cursor", "has_more"};

  std::vector<DeviceSummary> data{};
  std::optional<std::string> next_cursor{std::nullopt};
  bool has_more{};

  bool operator==(const DeviceListResponse& other) const {
    return data == other.data
        && next_cursor == other.next_cursor
        && has_more == other.has_more;
  }

  bool operator!=(const DeviceListResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: MyDeviceSummary
struct MyDeviceSummary {
  static constexpr std::array<std::string_view, 10> kWireFields = {"device", "organization_id", "organization_name", "project_name", "environment_kind", "is_personal_workspace", "hardware_board_family", "hardware_short_id", "paired_by_user_id", "standing_delegation_active"};

  DeviceSummary device{};
  std::string organization_id{};
  std::string organization_name{};
  std::string project_name{};
  std::string environment_kind{};
  bool is_personal_workspace{};
  std::optional<std::string> hardware_board_family{std::nullopt};
  std::optional<std::string> hardware_short_id{std::nullopt};
  std::optional<std::string> paired_by_user_id{std::nullopt};
  std::optional<bool> standing_delegation_active{std::nullopt};

  bool operator==(const MyDeviceSummary& other) const {
    return device == other.device
        && organization_id == other.organization_id
        && organization_name == other.organization_name
        && project_name == other.project_name
        && environment_kind == other.environment_kind
        && is_personal_workspace == other.is_personal_workspace
        && hardware_board_family == other.hardware_board_family
        && hardware_short_id == other.hardware_short_id
        && paired_by_user_id == other.paired_by_user_id
        && standing_delegation_active == other.standing_delegation_active;
  }

  bool operator!=(const MyDeviceSummary& other) const {
    return !(*this == other);
  }
};

// Source schema: MyDeviceListEnvelope
struct MyDeviceListResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  std::vector<MyDeviceSummary> data{};

  bool operator==(const MyDeviceListResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const MyDeviceListResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: ExchangeDeviceProvisioningRequest
struct DeviceProvisioningExchangeRequest {
  static constexpr std::array<std::string_view, 1> kWireFields = {"provisioning_code"};

  std::string provisioning_code{};

  bool operator==(const DeviceProvisioningExchangeRequest& other) const {
    return provisioning_code == other.provisioning_code;
  }

  bool operator!=(const DeviceProvisioningExchangeRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceCredentialMetadata
struct DeviceCredentialMetadata {
  static constexpr std::array<std::string_view, 5> kWireFields = {"id", "prefix", "status", "scopes", "created_at"};

  std::string id{};
  std::string prefix{};
  std::string status{};
  std::vector<std::string> scopes{};
  std::string created_at{};

  bool operator==(const DeviceCredentialMetadata& other) const {
    return id == other.id
        && prefix == other.prefix
        && status == other.status
        && scopes == other.scopes
        && created_at == other.created_at;
  }

  bool operator!=(const DeviceCredentialMetadata& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceCredentialResource
struct DeviceCredentialResource {
  static constexpr std::array<std::string_view, 3> kWireFields = {"device", "credential", "device_secret"};

  DeviceSummary device{};
  DeviceCredentialMetadata credential{};
  std::string device_secret{};

  bool operator==(const DeviceCredentialResource& other) const {
    return device == other.device
        && credential == other.credential
        && device_secret == other.device_secret;
  }

  bool operator!=(const DeviceCredentialResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceCredentialEnvelope
struct DeviceProvisioningExchangeResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DeviceCredentialResource data{};

  bool operator==(const DeviceProvisioningExchangeResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DeviceProvisioningExchangeResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceAccessTokenEnvelope.properties.data
struct DeviceAccessTokenResource {
  static constexpr std::array<std::string_view, 3> kWireFields = {"access_token", "token_type", "expires_at"};

  std::string access_token{};
  std::string token_type{};
  std::string expires_at{};

  bool operator==(const DeviceAccessTokenResource& other) const {
    return access_token == other.access_token
        && token_type == other.token_type
        && expires_at == other.expires_at;
  }

  bool operator!=(const DeviceAccessTokenResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DeviceAccessTokenEnvelope
struct DeviceAccessTokenResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DeviceAccessTokenResource data{};

  bool operator==(const DeviceAccessTokenResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DeviceAccessTokenResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: CreateDevicePairingSessionRequest
struct DevicePairingStartRequest {
  static constexpr std::array<std::string_view, 7> kWireFields = {"hardware_id", "board_family", "model", "gateway_host", "firmware_version", "hardware_variant", "application_type"};

  std::string hardware_id{};
  std::string board_family{};
  std::string model{};
  std::optional<std::string> gateway_host{std::nullopt};
  std::optional<std::string> firmware_version{std::nullopt};
  std::optional<std::string> hardware_variant{std::nullopt};
  std::optional<std::string> application_type{std::nullopt};

  bool operator==(const DevicePairingStartRequest& other) const {
    return hardware_id == other.hardware_id
        && board_family == other.board_family
        && model == other.model
        && gateway_host == other.gateway_host
        && firmware_version == other.firmware_version
        && hardware_variant == other.hardware_variant
        && application_type == other.application_type;
  }

  bool operator!=(const DevicePairingStartRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingSessionResource
struct DevicePairingSessionResource {
  static constexpr std::array<std::string_view, 9> kWireFields = {"id", "device_code", "user_code", "verification_uri", "verification_uri_complete", "hardware_short_id", "expires_in", "interval", "expires_at"};

  std::string id{};
  std::string device_code{};
  std::string user_code{};
  std::string verification_uri{};
  std::string verification_uri_complete{};
  std::string hardware_short_id{};
  std::int32_t expires_in{};
  std::int32_t interval{};
  std::string expires_at{};

  bool operator==(const DevicePairingSessionResource& other) const {
    return id == other.id
        && device_code == other.device_code
        && user_code == other.user_code
        && verification_uri == other.verification_uri
        && verification_uri_complete == other.verification_uri_complete
        && hardware_short_id == other.hardware_short_id
        && expires_in == other.expires_in
        && interval == other.interval
        && expires_at == other.expires_at;
  }

  bool operator!=(const DevicePairingSessionResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingSessionEnvelope
struct DevicePairingStartResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DevicePairingSessionResource data{};

  bool operator==(const DevicePairingStartResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DevicePairingStartResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: PollDevicePairingSessionRequest
struct DevicePairingPollRequest {
  static constexpr std::array<std::string_view, 1> kWireFields = {"device_code"};

  std::string device_code{};

  bool operator==(const DevicePairingPollRequest& other) const {
    return device_code == other.device_code;
  }

  bool operator!=(const DevicePairingPollRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingPollResource
struct DevicePairingPollResource {
  static constexpr std::array<std::string_view, 9> kWireFields = {"status", "interval", "expires_at", "device_id", "device_secret", "control_api_url", "gateway_host", "environment_id", "project_id"};

  std::string status{};
  std::int32_t interval{};
  std::string expires_at{};
  std::optional<std::string> device_id{std::nullopt};
  std::optional<std::string> device_secret{std::nullopt};
  std::optional<std::string> control_api_url{std::nullopt};
  std::optional<std::string> gateway_host{std::nullopt};
  std::optional<std::string> environment_id{std::nullopt};
  std::optional<std::string> project_id{std::nullopt};

  bool operator==(const DevicePairingPollResource& other) const {
    return status == other.status
        && interval == other.interval
        && expires_at == other.expires_at
        && device_id == other.device_id
        && device_secret == other.device_secret
        && control_api_url == other.control_api_url
        && gateway_host == other.gateway_host
        && environment_id == other.environment_id
        && project_id == other.project_id;
  }

  bool operator!=(const DevicePairingPollResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingPollEnvelope
struct DevicePairingPollResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DevicePairingPollResource data{};

  bool operator==(const DevicePairingPollResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DevicePairingPollResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingWorkspaceSummary
struct DevicePairingWorkspaceSummary {
  static constexpr std::array<std::string_view, 7> kWireFields = {"organization_id", "organization_name", "is_personal", "project_id", "project_name", "environment_id", "environment_kind"};

  std::string organization_id{};
  std::string organization_name{};
  bool is_personal{};
  std::string project_id{};
  std::string project_name{};
  std::string environment_id{};
  std::string environment_kind{};

  bool operator==(const DevicePairingWorkspaceSummary& other) const {
    return organization_id == other.organization_id
        && organization_name == other.organization_name
        && is_personal == other.is_personal
        && project_id == other.project_id
        && project_name == other.project_name
        && environment_id == other.environment_id
        && environment_kind == other.environment_kind;
  }

  bool operator!=(const DevicePairingWorkspaceSummary& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingLookupResource
struct DevicePairingLookupResource {
  static constexpr std::array<std::string_view, 14> kWireFields = {"session_id", "status", "application_type", "board_family", "hardware_short_id", "model", "firmware_version", "hardware_variant", "ownership_state", "existing_device_id", "existing_project_id", "existing_environment_id", "expires_at", "workspaces"};

  std::string session_id{};
  std::string status{};
  std::optional<std::string> application_type{std::nullopt};
  std::string board_family{};
  std::string hardware_short_id{};
  std::string model{};
  std::optional<std::string> firmware_version{std::nullopt};
  std::optional<std::string> hardware_variant{std::nullopt};
  std::string ownership_state{};
  std::optional<std::string> existing_device_id{std::nullopt};
  std::optional<std::string> existing_project_id{std::nullopt};
  std::optional<std::string> existing_environment_id{std::nullopt};
  std::string expires_at{};
  std::vector<DevicePairingWorkspaceSummary> workspaces{};

  bool operator==(const DevicePairingLookupResource& other) const {
    return session_id == other.session_id
        && status == other.status
        && application_type == other.application_type
        && board_family == other.board_family
        && hardware_short_id == other.hardware_short_id
        && model == other.model
        && firmware_version == other.firmware_version
        && hardware_variant == other.hardware_variant
        && ownership_state == other.ownership_state
        && existing_device_id == other.existing_device_id
        && existing_project_id == other.existing_project_id
        && existing_environment_id == other.existing_environment_id
        && expires_at == other.expires_at
        && workspaces == other.workspaces;
  }

  bool operator!=(const DevicePairingLookupResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingLookupEnvelope
struct DevicePairingLookupResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DevicePairingLookupResource data{};

  bool operator==(const DevicePairingLookupResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DevicePairingLookupResponse& other) const {
    return !(*this == other);
  }
};

// Source schema: ClaimDevicePairingSessionRequest
struct DevicePairingConfirmRequest {
  static constexpr std::array<std::string_view, 7> kWireFields = {"user_code", "workspace_mode", "project_id", "environment_id", "device_name", "transfer_confirmed", "copy_configuration"};

  std::string user_code{};
  std::string workspace_mode{};
  std::optional<std::string> project_id{std::nullopt};
  std::optional<std::string> environment_id{std::nullopt};
  std::optional<std::string> device_name{std::nullopt};
  std::optional<bool> transfer_confirmed{std::nullopt};
  std::optional<bool> copy_configuration{std::nullopt};

  bool operator==(const DevicePairingConfirmRequest& other) const {
    return user_code == other.user_code
        && workspace_mode == other.workspace_mode
        && project_id == other.project_id
        && environment_id == other.environment_id
        && device_name == other.device_name
        && transfer_confirmed == other.transfer_confirmed
        && copy_configuration == other.copy_configuration;
  }

  bool operator!=(const DevicePairingConfirmRequest& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingClaimResource
struct DevicePairingClaimResource {
  static constexpr std::array<std::string_view, 10> kWireFields = {"session_id", "status", "device", "organization_id", "project_id", "environment_id", "application_id", "source_id", "reused_existing_device", "standing_consent_required"};

  std::string session_id{};
  std::string status{};
  DeviceSummary device{};
  std::string organization_id{};
  std::string project_id{};
  std::string environment_id{};
  std::string application_id{};
  std::optional<std::string> source_id{std::nullopt};
  bool reused_existing_device{};
  bool standing_consent_required{};

  bool operator==(const DevicePairingClaimResource& other) const {
    return session_id == other.session_id
        && status == other.status
        && device == other.device
        && organization_id == other.organization_id
        && project_id == other.project_id
        && environment_id == other.environment_id
        && application_id == other.application_id
        && source_id == other.source_id
        && reused_existing_device == other.reused_existing_device
        && standing_consent_required == other.standing_consent_required;
  }

  bool operator!=(const DevicePairingClaimResource& other) const {
    return !(*this == other);
  }
};

// Source schema: DevicePairingClaimEnvelope
struct DevicePairingConfirmResponse {
  static constexpr std::array<std::string_view, 1> kWireFields = {"data"};

  DevicePairingClaimResource data{};

  bool operator==(const DevicePairingConfirmResponse& other) const {
    return data == other.data;
  }

  bool operator!=(const DevicePairingConfirmResponse& other) const {
    return !(*this == other);
  }
};

} // namespace onesay::control::generated

#endif // ONESAY_CONTROL_GENERATED_MODELS_HPP
