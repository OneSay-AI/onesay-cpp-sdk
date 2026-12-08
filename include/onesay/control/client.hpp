#pragma once
#ifndef ONESAY_CONTROL_CLIENT_HPP
#define ONESAY_CONTROL_CLIENT_HPP

#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_models.hpp"
#include "onesay/control/generated/generated_spec.hpp"
#include "onesay/control/transport.hpp"

namespace onesay::control {

// Supplies a short-lived user, app, or device bearer token (ControlClient)
// or backend server API credential (ServerClient).
using TokenProvider = std::function<std::string()>;
using IdempotencyKeyGenerator = std::function<std::string()>;

struct RawResponse {
  int status_code{0};
  std::string request_id{};
  std::vector<std::pair<std::string, std::string>> headers{};
  std::string body{};
  std::optional<int> retry_after_ms{std::nullopt};
};

template <typename T>
struct ApiResponse {
  T data{};
  int status_code{0};
  std::string request_id{};
  std::vector<std::pair<std::string, std::string>> headers{};
};

struct RtcConnectionCreateResult {
  std::optional<generated::RTCConnectionAdmissionResource> admitted{std::nullopt};
  std::optional<generated::RTCRoomPreparationAcceptedResource> preparing{std::nullopt};
};

struct DeviceAgentCallStartResult {
  std::optional<generated::DeviceAgentCallResource> started{std::nullopt};
  std::optional<generated::RTCRoomPreparationAcceptedResource> preparing{std::nullopt};
};

struct CallOptions {
  std::map<std::string, std::string> path_params{};
  std::map<std::string, std::string> query_params{};
  std::optional<std::string> idempotency_key{std::nullopt};
  std::optional<std::string> delegation_id{std::nullopt};
  std::optional<std::string> registry_digest{std::nullopt};
  std::optional<std::size_t> max_response_bytes{std::nullopt};
  std::optional<int> timeout_ms{std::nullopt};
  std::vector<int> accepted_status_codes{};
  std::shared_ptr<std::atomic<bool>> cancel_flag{};
};

struct ControlClientConfig {
  generated::OneSayEnvironment environment{generated::OneSayEnvironment::production()};
  std::optional<std::string> bearer_token{std::nullopt};
  TokenProvider token_provider{};
  std::shared_ptr<HttpTransport> transport{};
  std::optional<int> contract_protocol{std::nullopt};
  std::optional<std::string> default_registry_digest{std::nullopt};
  int default_timeout_ms{kDefaultHttpTimeoutMs};
  std::size_t default_max_response_bytes{kControlMaxResponseBytes};
  IdempotencyKeyGenerator idempotency_generator{};
};

struct ServerClientConfig {
  generated::OneSayEnvironment environment{generated::OneSayEnvironment::production()};
  std::optional<std::string> api_key{std::nullopt};
  TokenProvider credential_provider{};
  std::shared_ptr<HttpTransport> transport{};
  std::optional<int> contract_protocol{std::nullopt};
  std::optional<std::string> default_registry_digest{std::nullopt};
  int default_timeout_ms{kDefaultHttpTimeoutMs};
  std::size_t default_max_response_bytes{kControlMaxResponseBytes};
  IdempotencyKeyGenerator idempotency_generator{};
};

namespace detail {

class BaseClientImpl;

} // namespace detail

// Thread-safe Control API client for public, companion, embedded, and robotics client apps.
// Strictly rejects server-only osp_* API keys both at construction and on every token_provider() call.
class ControlClient {
 public:
  explicit ControlClient(ControlClientConfig config = {});

  const generated::OneSayEnvironment& environment() const noexcept;
  const std::string& resolved_registry_digest() const noexcept;

  RawResponse execute_raw(
      generated::OperationId op,
      const std::optional<generated::JsonValue>& body = std::nullopt,
      const CallOptions& options = {}) const;

  // Typed Control API methods (RTC, Guest, Device, RFC 8628 Hardware Pairing).
  ApiResponse<generated::AgentCallJoinResource> join_agent_call(
      const generated::AgentCallJoinRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<generated::VisitorContentConsentResource> grant_visitor_content_consent(
      const generated::VisitorConsentRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<generated::VisitorContentConsentResource> withdraw_visitor_content_consent(
      const generated::VisitorConsentWithdrawRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<RtcConnectionCreateResult> create_rtc_connection(
      const generated::RTCConnectionCreateRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<generated::RTCConnectionResource> get_rtc_connection(
      std::string_view connection_id,
      const CallOptions& options = {}) const;

  RawResponse revoke_rtc_connection(
      std::string_view connection_id,
      const CallOptions& options = {}) const;

  ApiResponse<generated::RTCMediaKeysResource> get_rtc_media_keys(
      std::string_view connection_id,
      const CallOptions& options = {}) const;

  ApiResponse<DeviceAgentCallStartResult> start_device_agent_call(
      std::string_view device_id,
      const generated::DeviceAgentCallStartRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<std::vector<generated::DeviceAgentCallState>> get_device_agent_call(
      std::string_view device_id,
      const CallOptions& options = {}) const;

  ApiResponse<generated::DevicePairingLookupResource> lookup_device_pairing(
      std::string_view user_code,
      const CallOptions& options = {}) const;

  ApiResponse<generated::DevicePairingClaimResource> claim_device_pairing(
      const generated::DevicePairingConfirmRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<std::vector<generated::MyDeviceSummary>> list_my_devices(
      const CallOptions& options = {}) const;

 private:
  std::shared_ptr<const detail::BaseClientImpl> impl_;
};

// Thread-safe Control API client for trusted backend and robotics control-plane services.
// Explicitly permits server-side osp_* API keys; isolated from public ControlClient.
class ServerClient {
 public:
  explicit ServerClient(ServerClientConfig config = {});

  const generated::OneSayEnvironment& environment() const noexcept;
  const std::string& resolved_registry_digest() const noexcept;

  RawResponse execute_raw(
      generated::OperationId op,
      const std::optional<generated::JsonValue>& body = std::nullopt,
      const CallOptions& options = {}) const;

  ApiResponse<generated::AgentCallJoinResource> join_agent_call(
      const generated::AgentCallJoinRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<generated::VisitorContentConsentResource> grant_visitor_content_consent(
      const generated::VisitorConsentRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<generated::VisitorContentConsentResource> withdraw_visitor_content_consent(
      const generated::VisitorConsentWithdrawRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<RtcConnectionCreateResult> create_rtc_connection(
      const generated::RTCConnectionCreateRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<generated::RTCConnectionResource> get_rtc_connection(
      std::string_view connection_id,
      const CallOptions& options = {}) const;

  RawResponse revoke_rtc_connection(
      std::string_view connection_id,
      const CallOptions& options = {}) const;

  ApiResponse<generated::RTCMediaKeysResource> get_rtc_media_keys(
      std::string_view connection_id,
      const CallOptions& options = {}) const;

  ApiResponse<DeviceAgentCallStartResult> start_device_agent_call(
      std::string_view device_id,
      const generated::DeviceAgentCallStartRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<std::vector<generated::DeviceAgentCallState>> get_device_agent_call(
      std::string_view device_id,
      const CallOptions& options = {}) const;

  ApiResponse<generated::DevicePairingLookupResource> lookup_device_pairing(
      std::string_view user_code,
      const CallOptions& options = {}) const;

  ApiResponse<generated::DevicePairingClaimResource> claim_device_pairing(
      const generated::DevicePairingConfirmRequest& request,
      const CallOptions& options = {}) const;

  ApiResponse<std::vector<generated::MyDeviceSummary>> list_my_devices(
      const CallOptions& options = {}) const;

 private:
  std::shared_ptr<const detail::BaseClientImpl> impl_;
};

} // namespace onesay::control

#endif // ONESAY_CONTROL_CLIENT_HPP
