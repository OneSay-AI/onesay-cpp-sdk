#include "onesay/control/client.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "onesay/control/crypto.hpp"
#include "onesay/control/idempotency.hpp"
#include "onesay/control/json.hpp"
#include "onesay/control/pairing.hpp"

namespace onesay::control {

namespace {

bool is_valid_64_lower_hex(std::string_view digest) noexcept {
  if (digest.size() != 64u) return false;
  for (char ch : digest) {
    const bool ok = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    if (!ok) return false;
  }
  return true;
}

std::string validate_served_registry_digest(std::string_view raw) {
  const std::string_view trimmed = trim_whitespace(raw);
  if (!is_valid_64_lower_hex(trimmed)) {
    throw OneSayError::invalid_input(
        std::string(generated::kRegistryDigestHeader) + " must be a 64-character lowercase hex SHA-256 digest");
  }
  if (const auto proto = generated::lookup_contract_protocol_by_digest(trimmed); proto.has_value() && !proto->served) {
    throw OneSayError::invalid_input(
        "contract protocol v" + std::to_string(proto->version) + " registry digest is not currently served");
  }
  return std::string(trimmed);
}

std::string resolve_configured_digest(
    const std::optional<int>& contract_protocol,
    const std::optional<std::string>& default_digest) {
  if (contract_protocol.has_value() && default_digest.has_value()) {
    const auto proto = generated::lookup_contract_protocol(*contract_protocol);
    if (!proto.has_value() || !proto->served) {
      throw OneSayError::invalid_input(
          "contract protocol v" + std::to_string(*contract_protocol) + " is not currently served");
    }
    const std::string valid = validate_served_registry_digest(*default_digest);
    if (valid != proto->digest) {
      throw OneSayError::invalid_input("default_registry_digest does not match configured contract_protocol");
    }
    return valid;
  }
  if (contract_protocol.has_value()) {
    const auto proto = generated::lookup_contract_protocol(*contract_protocol);
    if (!proto.has_value() || !proto->served) {
      throw OneSayError::invalid_input(
          "contract protocol v" + std::to_string(*contract_protocol) + " is not currently served");
    }
    return std::string(proto->digest);
  }
  if (default_digest.has_value()) {
    return validate_served_registry_digest(*default_digest);
  }
  const auto& sdk_proto = generated::sdk_default_contract_protocol();
  if (!sdk_proto.served) {
    return {};
  }
  return std::string(sdk_proto.digest);
}

std::string percent_encode_component(std::string_view raw) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(raw.size());
  for (char ch : raw) {
    const auto uc = static_cast<unsigned char>(ch);
    const bool unreserved = (uc >= 'A' && uc <= 'Z')
                         || (uc >= 'a' && uc <= 'z')
                         || (uc >= '0' && uc <= '9')
                         || uc == '-' || uc == '_' || uc == '.' || uc == '~';
    if (unreserved) {
      out.push_back(ch);
    } else {
      out.push_back('%');
      out.push_back(kHex[(uc >> 4) & 0x0fu]);
      out.push_back(kHex[uc & 0x0fu]);
    }
  }
  return out;
}

std::string build_operation_url(
    const generated::OneSayEnvironment& env,
    const generated::OperationSpec& spec,
    const std::map<std::string, std::string>& path_params,
    const std::map<std::string, std::string>& query_params) {
  std::string resolved_path(spec.path);
  for (std::string_view param_name : spec.path_params) {
    const auto it = path_params.find(std::string(param_name));
    if (it == path_params.end() || it->second.empty()) {
      throw OneSayError::invalid_input(
          "missing required path parameter '" + std::string(param_name)
          + "' for operation '" + std::string(spec.wire_id) + "'");
    }
    const std::string placeholder = "{" + std::string(param_name) + "}";
    const std::string encoded = percent_encode_component(it->second);
    std::size_t pos = 0u;
    while ((pos = resolved_path.find(placeholder, pos)) != std::string::npos) {
      resolved_path.replace(pos, placeholder.size(), encoded);
      pos += encoded.size();
    }
  }
  if (resolved_path.find('{') != std::string::npos || resolved_path.find('}') != std::string::npos) {
    throw OneSayError::invalid_input("unresolved path template parameter in '" + resolved_path + "'");
  }

  std::string full_url = env.resolve_url(resolved_path);
  if (!query_params.empty()) {
    full_url.push_back('?');
    bool first = true;
    for (const auto& kv : query_params) {
      if (!first) full_url.push_back('&');
      first = false;
      full_url += percent_encode_component(kv.first);
      full_url.push_back('=');
      full_url += percent_encode_component(kv.second);
    }
  }
  return full_url;
}

CallOptions with_rtc_cap(const CallOptions& options, std::vector<int> accepted = {}) {
  CallOptions merged = options;
  if (!merged.max_response_bytes.has_value()) {
    merged.max_response_bytes = kRtcMaxResponseBytes;
  }
  if (!accepted.empty()) {
    merged.accepted_status_codes = std::move(accepted);
  }
  return merged;
}

} // namespace

namespace detail {

class BaseClientImpl {
 public:
  enum class AuthKind {
    Anonymous,
    Static,
    Provider,
  };

  BaseClientImpl(
      generated::OneSayEnvironment env,
      bool allow_server_api_key,
      AuthKind auth_kind,
      std::string static_token,
      TokenProvider token_provider,
      std::shared_ptr<HttpTransport> transport,
      std::string registry_digest,
      int default_timeout_ms,
      std::size_t default_max_response_bytes,
      IdempotencyKeyGenerator idempotency_generator)
      : environment_(std::move(env)),
        allow_server_api_key_(allow_server_api_key),
        auth_kind_(auth_kind),
        static_token_(std::move(static_token)),
        token_provider_(std::move(token_provider)),
        transport_(std::move(transport)),
        registry_digest_(std::move(registry_digest)),
        default_timeout_ms_(default_timeout_ms),
        default_max_response_bytes_(default_max_response_bytes),
        idempotency_generator_(std::move(idempotency_generator)) {}

  ~BaseClientImpl() {
    secure_zeroize(static_token_);
  }

  const generated::OneSayEnvironment& environment() const noexcept { return environment_; }
  const std::string& resolved_registry_digest() const noexcept { return registry_digest_; }

  std::string resolve_credential() const {
    if (auth_kind_ == AuthKind::Anonymous) {
      throw OneSayError(
          generated::ErrorCode::AuthenticationRequired,
          "authentication_required",
          0,
          "sdk.auth_required",
          "this operation requires a credential; client was initialized in anonymous mode",
          {},
          std::nullopt,
          std::nullopt,
          false);
    }
    if (auth_kind_ == AuthKind::Static) {
      return allow_server_api_key_
          ? validate_server_credential(static_token_)
          : validate_client_bearer_token(static_token_);
    }
    std::string raw;
    try {
      raw = token_provider_();
    } catch (const OneSayError&) {
      throw;
    } catch (const std::exception& ex) {
      throw OneSayError::network(std::string("token provider failed: ") + ex.what(), true);
    }
    return allow_server_api_key_
        ? validate_server_credential(raw)
        : validate_client_bearer_token(raw);
  }

  RawResponse execute_raw(
      generated::OperationId op,
      const std::optional<generated::JsonValue>& body,
      const CallOptions& options) const {
    const auto spec_opt = generated::lookup_operation(op);
    if (!spec_opt.has_value()) {
      throw OneSayError::invalid_input("unknown OneSay operation");
    }
    const auto& spec = *spec_opt;

    const std::size_t max_bytes = options.max_response_bytes.value_or(default_max_response_bytes_);
    const int timeout_ms = options.timeout_ms.value_or(default_timeout_ms_);
    if (max_bytes < 1u) {
      throw OneSayError::invalid_input("max_response_bytes must be >= 1");
    }
    if (timeout_ms <= 0 || timeout_ms > kMaxHttpTimeoutMs) {
      throw OneSayError::invalid_input("timeout_ms must be > 0 and <= 120000");
    }

    HttpRequest req;
    req.method = std::string(generated::http_method_to_string(spec.method));
    req.url = build_operation_url(environment_, spec, options.path_params, options.query_params);
    req.timeout_ms = timeout_ms;
    req.max_response_bytes = max_bytes;
    req.cancel_flag = options.cancel_flag;
    req.headers.emplace_back("Accept", "application/json");

    if (body.has_value()) {
      req.body = dump_json(*body);
      req.headers.emplace_back("Content-Type", "application/json");
    }

    // Authorization header: NEVER sent on anonymous or provisioning-code endpoints.
    switch (spec.auth) {
      case generated::AuthMode::Anonymous:
      case generated::AuthMode::ProvisioningCode:
        break;
      case generated::AuthMode::Bearer:
      case generated::AuthMode::DeviceSecret: {
        const std::string token = resolve_credential();
        req.headers.emplace_back("Authorization", "Bearer " + token);
        break;
      }
    }

    // Idempotency-Key header.
    switch (spec.idempotency) {
      case generated::IdempotencyMode::Required: {
        const std::string key = (options.idempotency_key.has_value() && !options.idempotency_key->empty())
            ? *options.idempotency_key
            : idempotency_generator_();
        req.headers.emplace_back(std::string(generated::kIdempotencyKeyHeader), validate_idempotency_key(key));
        break;
      }
      case generated::IdempotencyMode::Optional:
      case generated::IdempotencyMode::None: {
        if (options.idempotency_key.has_value() && !options.idempotency_key->empty()) {
          req.headers.emplace_back(
              std::string(generated::kIdempotencyKeyHeader),
              validate_idempotency_key(*options.idempotency_key));
        }
        break;
      }
    }

    // OneSay-Delegation-Id header.
    if (options.delegation_id.has_value() && !options.delegation_id->empty()) {
      const std::string_view trimmed = trim_whitespace(*options.delegation_id);
      if (trimmed.empty() || has_ascii_control(trimmed)) {
        throw OneSayError::invalid_input(
            std::string(generated::kDelegationIdHeader) + " must be non-empty without control characters");
      }
      req.headers.emplace_back(std::string(generated::kDelegationIdHeader), std::string(trimmed));
    }

    // OneSay-Registry-Digest header rules:
    // 1. NEVER sent on Device-principal operations.
    // 2. Sent ONLY when spec.admits_registry_digest == true AND protocol is served.
    // 3. Explicit unserved digest (e.g. V7) is strictly rejected.
    // 4. On anonymous operations, never auto-attach client's default digest; attach only if
    //    explicitly requested or required by a served protocol > kSdkContractProtocol.
    const bool is_device_principal = spec.is_device_principal
        || spec.auth == generated::AuthMode::DeviceSecret
        || spec.auth == generated::AuthMode::ProvisioningCode;
    if (is_device_principal) {
      if (options.registry_digest.has_value()) {
        throw OneSayError::invalid_input(
            "device-principal operation '" + std::string(spec.wire_id) + "' must not send "
            + std::string(generated::kRegistryDigestHeader));
      }
    } else if (options.registry_digest.has_value()) {
      if (!spec.admits_registry_digest) {
        throw OneSayError::invalid_input(
            "operation '" + std::string(spec.wire_id) + "' does not admit "
            + std::string(generated::kRegistryDigestHeader));
      }
      const std::string valid_digest = validate_served_registry_digest(*options.registry_digest);
      req.headers.emplace_back(std::string(generated::kRegistryDigestHeader), valid_digest);
    } else if (spec.admits_registry_digest) {
      const auto min_proto = generated::lookup_contract_protocol(spec.minimum_protocol);
      const bool op_proto_served = (spec.minimum_protocol <= generated::kSdkContractProtocol)
          || (min_proto.has_value() && min_proto->served);
      if (op_proto_served) {
        if (spec.auth == generated::AuthMode::Anonymous) {
          if (spec.minimum_protocol > generated::kSdkContractProtocol
              && min_proto.has_value() && min_proto->served) {
            req.headers.emplace_back(std::string(generated::kRegistryDigestHeader), std::string(min_proto->digest));
          }
        } else if (!registry_digest_.empty()) {
          req.headers.emplace_back(std::string(generated::kRegistryDigestHeader), registry_digest_);
        } else if (spec.minimum_protocol > generated::kSdkContractProtocol
                   && min_proto.has_value() && min_proto->served) {
          req.headers.emplace_back(std::string(generated::kRegistryDigestHeader), std::string(min_proto->digest));
        }
      }
    }

    HttpResponse http_resp = transport_->send(req);

    const std::string request_id(
        trim_whitespace(http_resp.find_header(generated::kRequestIdHeader).value_or(std::string_view{})));
    const auto now_secs = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto retry_after_ms = http_resp.find_header("Retry-After").has_value()
        ? parse_retry_after_ms(*http_resp.find_header("Retry-After"), now_secs)
        : std::nullopt;

    if (http_resp.body.size() > max_bytes) {
      throw OneSayError::response_too_large(max_bytes, http_resp.status_code, request_id);
    }
    if (http_resp.status_code >= 300 && http_resp.status_code < 400) {
      throw OneSayError::redirect_refused(http_resp.status_code, request_id);
    }

    bool accepted = false;
    if (!options.accepted_status_codes.empty()) {
      accepted = std::find(
                     options.accepted_status_codes.begin(),
                     options.accepted_status_codes.end(),
                     http_resp.status_code)
          != options.accepted_status_codes.end();
    } else {
      accepted = http_resp.status_code >= 200 && http_resp.status_code <= 299;
    }
    if (!accepted) {
      throw decode_api_error(http_resp.body, http_resp.status_code, request_id, retry_after_ms);
    }

    RawResponse out;
    out.status_code = http_resp.status_code;
    out.request_id = request_id;
    out.headers = std::move(http_resp.headers);
    out.body = std::move(http_resp.body);
    out.retry_after_ms = retry_after_ms;
    return out;
  }

  ApiResponse<generated::AgentCallJoinResource> join_agent_call(
      const generated::AgentCallJoinRequest& request,
      const CallOptions& options) const {
    const RawResponse raw = execute_raw(
        generated::OperationId::JoinAgentCall,
        to_json(request),
        with_rtc_cap(options));
    const auto parsed = parse_json(raw.body);
    const auto envelope = agent_call_join_response_from_json(parsed);
    return ApiResponse<generated::AgentCallJoinResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<generated::VisitorContentConsentResource> grant_visitor_content_consent(
      const generated::VisitorConsentRequest& request,
      const CallOptions& options) const {
    const RawResponse raw = execute_raw(
        generated::OperationId::GrantVisitorContentConsent,
        to_json(request),
        with_rtc_cap(options));
    const auto parsed = parse_json(raw.body);
    const auto envelope = visitor_consent_response_from_json(parsed);
    return ApiResponse<generated::VisitorContentConsentResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<generated::VisitorContentConsentResource> withdraw_visitor_content_consent(
      const generated::VisitorConsentWithdrawRequest& request,
      const CallOptions& options) const {
    const RawResponse raw = execute_raw(
        generated::OperationId::WithdrawVisitorContentConsent,
        to_json(request),
        with_rtc_cap(options));
    const auto parsed = parse_json(raw.body);
    const auto envelope = visitor_consent_response_from_json(parsed);
    return ApiResponse<generated::VisitorContentConsentResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<RtcConnectionCreateResult> create_rtc_connection(
      const generated::RTCConnectionCreateRequest& request,
      const CallOptions& options) const {
    const RawResponse raw = execute_raw(
        generated::OperationId::CreateRtcConnection,
        to_json(request),
        with_rtc_cap(options, {200, 201, 202}));
    const auto parsed = parse_json(raw.body);
    RtcConnectionCreateResult result;
    if (raw.status_code == 202) {
      result.preparing = rtc_room_preparation_accepted_response_from_json(parsed).data;
    } else {
      result.admitted = rtc_connection_create_response_from_json(parsed).data;
    }
    return ApiResponse<RtcConnectionCreateResult>{
        std::move(result), raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<generated::RTCConnectionResource> get_rtc_connection(
      std::string_view connection_id,
      const CallOptions& options) const {
    CallOptions opts = with_rtc_cap(options);
    opts.path_params["connection_id"] = std::string(connection_id);
    const RawResponse raw = execute_raw(generated::OperationId::GetRtcConnection, std::nullopt, opts);
    const auto parsed = parse_json(raw.body);
    const auto envelope = rtc_connection_response_from_json(parsed);
    return ApiResponse<generated::RTCConnectionResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  RawResponse revoke_rtc_connection(std::string_view connection_id, const CallOptions& options) const {
    CallOptions opts = options;
    opts.path_params["connection_id"] = std::string(connection_id);
    return execute_raw(generated::OperationId::RevokeRtcConnection, std::nullopt, opts);
  }

  ApiResponse<generated::RTCMediaKeysResource> get_rtc_media_keys(
      std::string_view connection_id,
      const CallOptions& options) const {
    CallOptions opts = with_rtc_cap(options);
    opts.path_params["connection_id"] = std::string(connection_id);
    const RawResponse raw = execute_raw(generated::OperationId::GetRtcMediaKeys, std::nullopt, opts);
    const auto parsed = parse_json(raw.body);
    const auto envelope = rtc_media_keys_response_from_json(parsed);
    return ApiResponse<generated::RTCMediaKeysResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<DeviceAgentCallStartResult> start_device_agent_call(
      std::string_view device_id,
      const generated::DeviceAgentCallStartRequest& request,
      const CallOptions& options) const {
    CallOptions opts = with_rtc_cap(options, {200, 201, 202});
    opts.path_params["device_id"] = std::string(device_id);
    const RawResponse raw = execute_raw(
        generated::OperationId::StartDeviceAgentCall,
        to_json(request),
        opts);
    const auto parsed = parse_json(raw.body);
    DeviceAgentCallStartResult result;
    if (raw.status_code == 202) {
      result.preparing = rtc_room_preparation_accepted_response_from_json(parsed).data;
    } else {
      result.started = device_agent_call_response_from_json(parsed).data;
    }
    return ApiResponse<DeviceAgentCallStartResult>{
        std::move(result), raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<std::vector<generated::DeviceAgentCallState>> get_device_agent_call(
      std::string_view device_id,
      const CallOptions& options) const {
    CallOptions opts = with_rtc_cap(options);
    opts.path_params["device_id"] = std::string(device_id);
    const RawResponse raw = execute_raw(generated::OperationId::GetDeviceAgentCall, std::nullopt, opts);
    const auto parsed = parse_json(raw.body);
    const auto envelope = device_agent_call_list_response_from_json(parsed);
    return ApiResponse<std::vector<generated::DeviceAgentCallState>>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<generated::DevicePairingLookupResource> lookup_device_pairing(
      std::string_view user_code,
      const CallOptions& options) const {
    const std::string normalized = normalize_pairing_user_code(user_code);
    CallOptions opts = options;
    opts.query_params["user_code"] = normalized;
    const RawResponse raw = execute_raw(generated::OperationId::LookupDevicePairingSession, std::nullopt, opts);
    const auto parsed = parse_json(raw.body);
    assert_no_forbidden_pairing_secrets(parsed);
    const auto envelope = device_pairing_lookup_response_from_json(parsed);
    return ApiResponse<generated::DevicePairingLookupResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<generated::DevicePairingClaimResource> claim_device_pairing(
      const generated::DevicePairingConfirmRequest& request,
      const CallOptions& options) const {
    generated::DevicePairingConfirmRequest normalized_req = request;
    normalized_req.user_code = normalize_pairing_user_code(request.user_code);
    const RawResponse raw = execute_raw(
        generated::OperationId::ClaimDevicePairingSession,
        to_json(normalized_req),
        options);
    const auto parsed = parse_json(raw.body);
    assert_no_forbidden_pairing_secrets(parsed);
    const auto envelope = device_pairing_confirm_response_from_json(parsed);
    return ApiResponse<generated::DevicePairingClaimResource>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

  ApiResponse<std::vector<generated::MyDeviceSummary>> list_my_devices(const CallOptions& options) const {
    const RawResponse raw = execute_raw(generated::OperationId::ListMyDevices, std::nullopt, options);
    const auto parsed = parse_json(raw.body);
    assert_no_forbidden_pairing_secrets(parsed);
    const auto envelope = my_device_list_response_from_json(parsed);
    return ApiResponse<std::vector<generated::MyDeviceSummary>>{
        envelope.data, raw.status_code, raw.request_id, raw.headers};
  }

 private:
  generated::OneSayEnvironment environment_;
  bool allow_server_api_key_{false};
  AuthKind auth_kind_{AuthKind::Anonymous};
  std::string static_token_{};
  TokenProvider token_provider_{};
  std::shared_ptr<HttpTransport> transport_{};
  std::string registry_digest_{};
  int default_timeout_ms_{kDefaultHttpTimeoutMs};
  std::size_t default_max_response_bytes_{kControlMaxResponseBytes};
  IdempotencyKeyGenerator idempotency_generator_{};
};

} // namespace detail

namespace {

std::shared_ptr<const detail::BaseClientImpl> build_impl(
    const generated::OneSayEnvironment& env,
    bool allow_server_key,
    const std::optional<std::string>& static_cred,
    const TokenProvider& provider,
    const std::shared_ptr<HttpTransport>& transport,
    const std::optional<int>& contract_protocol,
    const std::optional<std::string>& default_registry_digest,
    int default_timeout_ms,
    std::size_t default_max_response_bytes,
    const IdempotencyKeyGenerator& idempotency_generator) {
  // Re-validate base URL through OneSayEnvironment::custom (preserving production name if matching).
  generated::OneSayEnvironment validated = generated::OneSayEnvironment::production();
  try {
    if (env == generated::OneSayEnvironment::production()) {
      validated = env;
    } else {
      validated = generated::OneSayEnvironment::custom(env.base_url());
    }
  } catch (const std::invalid_argument& ex) {
    throw OneSayError::invalid_input(ex.what());
  }

  if (default_timeout_ms <= 0 || default_timeout_ms > kMaxHttpTimeoutMs) {
    throw OneSayError::invalid_input("default_timeout_ms must be > 0 and <= 120000");
  }
  if (default_max_response_bytes < 1u) {
    throw OneSayError::invalid_input("default_max_response_bytes must be >= 1");
  }
  if (static_cred.has_value() && static_cast<bool>(provider)) {
    throw OneSayError::invalid_input("specify either a static credential or a token_provider, not both");
  }

  detail::BaseClientImpl::AuthKind auth_kind = detail::BaseClientImpl::AuthKind::Anonymous;
  std::string validated_static;
  if (static_cred.has_value()) {
    auth_kind = detail::BaseClientImpl::AuthKind::Static;
    validated_static = allow_server_key
        ? validate_server_credential(*static_cred)
        : validate_client_bearer_token(*static_cred);
  } else if (static_cast<bool>(provider)) {
    auth_kind = detail::BaseClientImpl::AuthKind::Provider;
  }

  const std::string resolved_digest = resolve_configured_digest(contract_protocol, default_registry_digest);
  auto resolved_transport = transport ? transport : create_default_transport();
  auto resolved_gen = idempotency_generator
      ? idempotency_generator
      : IdempotencyKeyGenerator([]() { return generate_idempotency_key(); });

  return std::make_shared<detail::BaseClientImpl>(
      std::move(validated),
      allow_server_key,
      auth_kind,
      std::move(validated_static),
      provider,
      std::move(resolved_transport),
      resolved_digest,
      default_timeout_ms,
      default_max_response_bytes,
      std::move(resolved_gen));
}

} // namespace

ControlClient::ControlClient(ControlClientConfig config)
    : impl_(build_impl(
          config.environment,
          false,
          config.bearer_token,
          config.token_provider,
          config.transport,
          config.contract_protocol,
          config.default_registry_digest,
          config.default_timeout_ms,
          config.default_max_response_bytes,
          config.idempotency_generator)) {}

const generated::OneSayEnvironment& ControlClient::environment() const noexcept {
  return impl_->environment();
}

const std::string& ControlClient::resolved_registry_digest() const noexcept {
  return impl_->resolved_registry_digest();
}

RawResponse ControlClient::execute_raw(
    generated::OperationId op,
    const std::optional<generated::JsonValue>& body,
    const CallOptions& options) const {
  return impl_->execute_raw(op, body, options);
}

ApiResponse<generated::AgentCallJoinResource> ControlClient::join_agent_call(
    const generated::AgentCallJoinRequest& request,
    const CallOptions& options) const {
  return impl_->join_agent_call(request, options);
}

ApiResponse<generated::VisitorContentConsentResource> ControlClient::grant_visitor_content_consent(
    const generated::VisitorConsentRequest& request,
    const CallOptions& options) const {
  return impl_->grant_visitor_content_consent(request, options);
}

ApiResponse<generated::VisitorContentConsentResource> ControlClient::withdraw_visitor_content_consent(
    const generated::VisitorConsentWithdrawRequest& request,
    const CallOptions& options) const {
  return impl_->withdraw_visitor_content_consent(request, options);
}

ApiResponse<RtcConnectionCreateResult> ControlClient::create_rtc_connection(
    const generated::RTCConnectionCreateRequest& request,
    const CallOptions& options) const {
  return impl_->create_rtc_connection(request, options);
}

ApiResponse<generated::RTCConnectionResource> ControlClient::get_rtc_connection(
    std::string_view connection_id,
    const CallOptions& options) const {
  return impl_->get_rtc_connection(connection_id, options);
}

RawResponse ControlClient::revoke_rtc_connection(
    std::string_view connection_id,
    const CallOptions& options) const {
  return impl_->revoke_rtc_connection(connection_id, options);
}

ApiResponse<generated::RTCMediaKeysResource> ControlClient::get_rtc_media_keys(
    std::string_view connection_id,
    const CallOptions& options) const {
  return impl_->get_rtc_media_keys(connection_id, options);
}

ApiResponse<DeviceAgentCallStartResult> ControlClient::start_device_agent_call(
    std::string_view device_id,
    const generated::DeviceAgentCallStartRequest& request,
    const CallOptions& options) const {
  return impl_->start_device_agent_call(device_id, request, options);
}

ApiResponse<std::vector<generated::DeviceAgentCallState>> ControlClient::get_device_agent_call(
    std::string_view device_id,
    const CallOptions& options) const {
  return impl_->get_device_agent_call(device_id, options);
}

ApiResponse<generated::DevicePairingLookupResource> ControlClient::lookup_device_pairing(
    std::string_view user_code,
    const CallOptions& options) const {
  return impl_->lookup_device_pairing(user_code, options);
}

ApiResponse<generated::DevicePairingClaimResource> ControlClient::claim_device_pairing(
    const generated::DevicePairingConfirmRequest& request,
    const CallOptions& options) const {
  return impl_->claim_device_pairing(request, options);
}

ApiResponse<std::vector<generated::MyDeviceSummary>> ControlClient::list_my_devices(
    const CallOptions& options) const {
  return impl_->list_my_devices(options);
}

ServerClient::ServerClient(ServerClientConfig config)
    : impl_(build_impl(
          config.environment,
          true,
          config.api_key,
          config.credential_provider,
          config.transport,
          config.contract_protocol,
          config.default_registry_digest,
          config.default_timeout_ms,
          config.default_max_response_bytes,
          config.idempotency_generator)) {}

const generated::OneSayEnvironment& ServerClient::environment() const noexcept {
  return impl_->environment();
}

const std::string& ServerClient::resolved_registry_digest() const noexcept {
  return impl_->resolved_registry_digest();
}

RawResponse ServerClient::execute_raw(
    generated::OperationId op,
    const std::optional<generated::JsonValue>& body,
    const CallOptions& options) const {
  return impl_->execute_raw(op, body, options);
}

ApiResponse<generated::AgentCallJoinResource> ServerClient::join_agent_call(
    const generated::AgentCallJoinRequest& request,
    const CallOptions& options) const {
  return impl_->join_agent_call(request, options);
}

ApiResponse<generated::VisitorContentConsentResource> ServerClient::grant_visitor_content_consent(
    const generated::VisitorConsentRequest& request,
    const CallOptions& options) const {
  return impl_->grant_visitor_content_consent(request, options);
}

ApiResponse<generated::VisitorContentConsentResource> ServerClient::withdraw_visitor_content_consent(
    const generated::VisitorConsentWithdrawRequest& request,
    const CallOptions& options) const {
  return impl_->withdraw_visitor_content_consent(request, options);
}

ApiResponse<RtcConnectionCreateResult> ServerClient::create_rtc_connection(
    const generated::RTCConnectionCreateRequest& request,
    const CallOptions& options) const {
  return impl_->create_rtc_connection(request, options);
}

ApiResponse<generated::RTCConnectionResource> ServerClient::get_rtc_connection(
    std::string_view connection_id,
    const CallOptions& options) const {
  return impl_->get_rtc_connection(connection_id, options);
}

RawResponse ServerClient::revoke_rtc_connection(
    std::string_view connection_id,
    const CallOptions& options) const {
  return impl_->revoke_rtc_connection(connection_id, options);
}

ApiResponse<generated::RTCMediaKeysResource> ServerClient::get_rtc_media_keys(
    std::string_view connection_id,
    const CallOptions& options) const {
  return impl_->get_rtc_media_keys(connection_id, options);
}

ApiResponse<DeviceAgentCallStartResult> ServerClient::start_device_agent_call(
    std::string_view device_id,
    const generated::DeviceAgentCallStartRequest& request,
    const CallOptions& options) const {
  return impl_->start_device_agent_call(device_id, request, options);
}

ApiResponse<std::vector<generated::DeviceAgentCallState>> ServerClient::get_device_agent_call(
    std::string_view device_id,
    const CallOptions& options) const {
  return impl_->get_device_agent_call(device_id, options);
}

ApiResponse<generated::DevicePairingLookupResource> ServerClient::lookup_device_pairing(
    std::string_view user_code,
    const CallOptions& options) const {
  return impl_->lookup_device_pairing(user_code, options);
}

ApiResponse<generated::DevicePairingClaimResource> ServerClient::claim_device_pairing(
    const generated::DevicePairingConfirmRequest& request,
    const CallOptions& options) const {
  return impl_->claim_device_pairing(request, options);
}

ApiResponse<std::vector<generated::MyDeviceSummary>> ServerClient::list_my_devices(
    const CallOptions& options) const {
  return impl_->list_my_devices(options);
}

} // namespace onesay::control
