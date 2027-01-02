// Code generated from OneSay canonical specs (SHA-256: 9417de6b5e4311d7667d331896ac78749397d12675e1042b6b6a1b5496c6dbea). DO NOT EDIT.
#pragma once
#ifndef ONESAY_CONTROL_GENERATED_SPEC_HPP
#define ONESAY_CONTROL_GENERATED_SPEC_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace onesay::control::generated {

inline constexpr std::string_view kSpecSha256 = "9417de6b5e4311d7667d331896ac78749397d12675e1042b6b6a1b5496c6dbea";
inline constexpr std::string_view kDefaultProductionBaseUrl = "https://api.onesay.com";
inline constexpr int kCurrentContractProtocol = 12;
inline constexpr int kSdkContractProtocol = 5;
inline constexpr std::size_t kOperationCount = 193;
inline constexpr std::size_t kErrorCodeCount = 113;
inline constexpr std::string_view kRegistryDigestHeader = "OneSay-Registry-Digest";
inline constexpr std::string_view kIdempotencyKeyHeader = "Idempotency-Key";
inline constexpr std::string_view kDelegationIdHeader = "OneSay-Delegation-Id";
inline constexpr std::string_view kRequestIdHeader = "X-OneSay-Request-ID";

inline const std::vector<int>& served_contract_protocols() {
  static const std::vector<int> kServed = {5, 6, 7, 8, 9, 10, 11, 12};
  return kServed;
}

inline const std::vector<std::string_view>& forbidden_client_credential_prefixes() {
  static const std::vector<std::string_view> kPrefixes = {"osp_"};
  return kPrefixes;
}

namespace detail {

inline bool starts_with(std::string_view value, std::string_view prefix) noexcept {
  return value.size() >= prefix.size() && value.compare(0, prefix.size(), prefix) == 0;
}

inline bool ends_with(std::string_view value, std::string_view suffix) noexcept {
  return value.size() >= suffix.size() && value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

inline std::string to_ascii_lower(std::string_view value) {
  std::string out(value);
  for (char& ch : out) {
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
  }
  return out;
}

inline std::string_view trim_ascii_whitespace(std::string_view value) noexcept {
  const auto is_ws = [](unsigned char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
  };
  std::size_t start = 0;
  while (start < value.size() && is_ws(static_cast<unsigned char>(value[start]))) {
    ++start;
  }
  std::size_t end = value.size();
  while (end > start && is_ws(static_cast<unsigned char>(value[end - 1]))) {
    --end;
  }
  return value.substr(start, end - start);
}

inline std::uint16_t parse_port(std::string_view port_text) {
  if (port_text.empty() || port_text.size() > 5) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  std::uint32_t value = 0;
  for (char ch : port_text) {
    if (ch < '0' || ch > '9') {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
    value = value * 10u + static_cast<std::uint32_t>(ch - '0');
  }
  if (value < 1u || value > 65535u) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  return static_cast<std::uint16_t>(value);
}

inline constexpr bool is_ascii_alpha(char ch) noexcept {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

inline constexpr bool is_ascii_digit(char ch) noexcept {
  return ch >= '0' && ch <= '9';
}

inline constexpr bool is_ascii_alnum(char ch) noexcept {
  return is_ascii_alpha(ch) || is_ascii_digit(ch);
}

inline bool is_valid_hostname(std::string_view host) noexcept {
  if (host.empty() || host.front() == '.' || host.find("..") != std::string_view::npos) {
    return false;
  }
  if (host.back() == '.') {
    host.remove_suffix(1);
  }
  if (host.empty()) {
    return false;
  }
  std::size_t pos = 0;
  while (pos <= host.size()) {
    const std::size_t dot = host.find('.', pos);
    const std::string_view label = dot == std::string_view::npos
        ? host.substr(pos)
        : host.substr(pos, dot - pos);
    if (label.empty() || label.front() == '-' || label.back() == '-') {
      return false;
    }
    for (char ch : label) {
      if (!is_ascii_alnum(ch) && ch != '-') {
        return false;
      }
    }
    if (dot == std::string_view::npos) {
      break;
    }
    pos = dot + 1;
  }
  return true;
}

inline bool parse_ipv6_literal(std::string_view literal, bool& is_loopback) noexcept {
  is_loopback = false;
  if (literal.empty() || literal.find(':') == std::string_view::npos) {
    return false;
  }
  if (literal.find(":::") != std::string_view::npos) {
    return false;
  }
  const std::size_t dcolon = literal.find("::");
  if (dcolon != std::string_view::npos && literal.find("::", dcolon + 2) != std::string_view::npos) {
    return false;
  }
  const auto parse_half = [](std::string_view part, std::uint16_t (&groups)[8], std::size_t& count) noexcept -> bool {
    count = 0;
    if (part.empty()) return true;
    if (part.front() == ':' || part.back() == ':') return false;
    std::size_t pos = 0;
    while (pos <= part.size()) {
      if (count >= 8) return false;
      const std::size_t colon = part.find(':', pos);
      const std::string_view g = colon == std::string_view::npos
          ? part.substr(pos)
          : part.substr(pos, colon - pos);
      if (g.empty() || g.size() > 4) return false;
      std::uint16_t val = 0;
      for (char ch : g) {
        std::uint16_t digit = 0;
        if (ch >= '0' && ch <= '9') digit = static_cast<std::uint16_t>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') digit = static_cast<std::uint16_t>(10 + (ch - 'a'));
        else if (ch >= 'A' && ch <= 'F') digit = static_cast<std::uint16_t>(10 + (ch - 'A'));
        else return false;
        val = static_cast<std::uint16_t>((val << 4) | digit);
      }
      groups[count++] = val;
      if (colon == std::string_view::npos) break;
      pos = colon + 1;
    }
    return true;
  };
  std::uint16_t left[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  std::uint16_t right[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  std::size_t left_len = 0;
  std::size_t right_len = 0;
  if (dcolon == std::string_view::npos) {
    if (!parse_half(literal, left, left_len) || left_len != 8) return false;
  } else {
    if (!parse_half(literal.substr(0, dcolon), left, left_len)) return false;
    if (!parse_half(literal.substr(dcolon + 2), right, right_len)) return false;
    if (left_len + right_len >= 8) return false;
  }
  std::uint16_t words[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  for (std::size_t i = 0; i < left_len; ++i) words[i] = left[i];
  for (std::size_t i = 0; i < right_len; ++i) words[8 - right_len + i] = right[i];
  is_loopback = words[0] == 0 && words[1] == 0 && words[2] == 0 && words[3] == 0
      && words[4] == 0 && words[5] == 0 && words[6] == 0 && words[7] == 1;
  return true;
}

inline std::string normalize_custom_base_url(std::string_view raw_url) {
  const std::string_view trimmed = trim_ascii_whitespace(raw_url);
  if (trimmed.empty()) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  for (char ch : trimmed) {
    const auto uc = static_cast<unsigned char>(ch);
    if (uc <= 0x20u || uc == 0x7Fu || ch == '\\') {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
  }
  if (trimmed.find('?') != std::string_view::npos || trimmed.find('#') != std::string_view::npos) {
    throw std::invalid_argument(
        "OneSay environment base URL must not contain credentials, query parameters, or fragments.");
  }
  const std::size_t scheme_sep = trimmed.find("://");
  if (scheme_sep == std::string_view::npos || scheme_sep == 0) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  const std::string_view scheme_raw = trimmed.substr(0, scheme_sep);
  if (!is_ascii_alpha(scheme_raw[0])) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  for (char ch : scheme_raw) {
    if (!is_ascii_alnum(ch) && ch != '+' && ch != '-' && ch != '.') {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
  }
  const std::string scheme = to_ascii_lower(scheme_raw);
  const std::string_view rest = trimmed.substr(scheme_sep + 3);
  const std::size_t slash = rest.find('/');
  const std::string_view authority = slash == std::string_view::npos ? rest : rest.substr(0, slash);
  const std::string_view path_raw = slash == std::string_view::npos ? std::string_view{} : rest.substr(slash);
  if (authority.empty()) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  if (authority.find('@') != std::string_view::npos) {
    throw std::invalid_argument(
        "OneSay environment base URL must not contain credentials, query parameters, or fragments.");
  }
  std::string formatted_host;
  std::string unbracketed_host;
  std::optional<std::uint16_t> port;
  bool is_ipv6_loopback = false;
  if (authority.front() == '[') {
    const std::size_t close = authority.find(']');
    if (close == std::string_view::npos || close <= 1) {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
    const std::string_view inner = authority.substr(1, close - 1);
    if (!parse_ipv6_literal(inner, is_ipv6_loopback)) {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
    const std::string_view trailing = authority.substr(close + 1);
    if (!trailing.empty()) {
      if (trailing.front() != ':') {
        throw std::invalid_argument("OneSay environment base URL is invalid.");
      }
      port = parse_port(trailing.substr(1));
    }
    unbracketed_host = is_ipv6_loopback ? std::string("::1") : to_ascii_lower(inner);
    formatted_host = "[" + unbracketed_host + "]";
  } else {
    if (authority.find('[') != std::string_view::npos || authority.find(']') != std::string_view::npos) {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
    const std::size_t colon = authority.find(':');
    std::string_view host_part = authority;
    if (colon != std::string_view::npos) {
      if (authority.find(':', colon + 1) != std::string_view::npos) {
        throw std::invalid_argument("OneSay environment base URL is invalid.");
      }
      host_part = authority.substr(0, colon);
      port = parse_port(authority.substr(colon + 1));
    }
    if (!is_valid_hostname(host_part)) {
      throw std::invalid_argument("OneSay environment base URL is invalid.");
    }
    unbracketed_host = to_ascii_lower(host_part);
    formatted_host = unbracketed_host;
  }
  std::string normalized_host = unbracketed_host;
  while (!normalized_host.empty() && normalized_host.back() == '.') {
    normalized_host.pop_back();
  }
  const std::string legacy_domain = std::string("onesay") + "." + "io";
  if (normalized_host == legacy_domain || ends_with(normalized_host, "." + legacy_domain)) {
    throw std::invalid_argument("OneSay environment base URL must not target a retired legacy domain.");
  }
  const bool is_loopback = is_ipv6_loopback || unbracketed_host == "localhost" || unbracketed_host == "127.0.0.1";
  if (!(scheme == "https" || (scheme == "http" && is_loopback))) {
    throw std::invalid_argument(
        "OneSay environment base URL must use HTTPS (or loopback HTTP for local development).");
  }
  std::string clean_path(path_raw);
  while (!clean_path.empty() && clean_path.back() == '/') {
    clean_path.pop_back();
  }
  if (clean_path == "/v1" || ends_with(clean_path, "/v1")) {
    clean_path.resize(clean_path.size() - 3);
    while (!clean_path.empty() && clean_path.back() == '/') {
      clean_path.pop_back();
    }
  }
  std::string result = scheme + "://" + formatted_host;
  if (port.has_value()) {
    const bool is_default = (scheme == "https" && *port == 443u) || (scheme == "http" && *port == 80u);
    if (!is_default) {
      result.push_back(':');
      result += std::to_string(*port);
    }
  }
  result += clean_path;
  while (!result.empty() && result.back() == '/') {
    result.pop_back();
  }
  if (result.empty()) {
    throw std::invalid_argument("OneSay environment base URL is invalid.");
  }
  return result;
}

} // namespace detail

class OneSayEnvironment {
 public:
  static OneSayEnvironment production() {
    return OneSayEnvironment("production", std::string(kDefaultProductionBaseUrl));
  }

  static OneSayEnvironment default_environment() {
    return production();
  }

  static OneSayEnvironment custom(std::string_view raw_url) {
    return OneSayEnvironment("custom", detail::normalize_custom_base_url(raw_url));
  }

  const std::string& name() const noexcept { return name_; }
  const std::string& base_url() const noexcept { return base_url_; }

  std::string api_base_url() const {
    return base_url_ + "/v1";
  }

  std::string resolve_url(std::string_view path) const {
    if (detail::starts_with(path, "/")) {
      return base_url_ + std::string(path);
    }
    return base_url_ + "/" + std::string(path);
  }

  bool operator==(const OneSayEnvironment& other) const noexcept {
    return name_ == other.name_ && base_url_ == other.base_url_;
  }

  bool operator!=(const OneSayEnvironment& other) const noexcept {
    return !(*this == other);
  }

 private:
  OneSayEnvironment(std::string name, std::string base_url)
      : name_(std::move(name)), base_url_(std::move(base_url)) {}

  std::string name_;
  std::string base_url_;
};

struct ContractProtocolSpec {
  int version{};
  std::string_view digest{};
  bool served{};
};

inline const std::vector<ContractProtocolSpec>& contract_protocols() {
  static const std::vector<ContractProtocolSpec> kProtocols = {
      {1, "9b51fe333df7b3136d2eb20bc0725b810663a40bf66dc62ae234d1f593d850bf", false},
      {2, "c372c6fc5dab8ed24436d6fcb6585f4d12ff4dd9ba5a94e9e7f466847194c959", false},
      {3, "c9b916e050fc3a91e086ee2b8ea6dc49d5ca6fe5dc70eb66422df07750f17cbe", false},
      {4, "7b6208391d017afd946df1f141590365c6c8f66d178eefdda04bf5f0ea257f72", false},
      {5, "b442540b23c2af9877d21bd0a993e9be041fc7970c6f92ea9703a0402a15fbd7", true},
      {6, "a4c96fea09f5a2f0b9dd7587208f2d85a7c51db65a6b53a283a3960d8460c24b", true},
      {7, "24a36dbdc049996010ac0bfe5a209967d9f23dc7f7915a7f979363eb9f1fedd5", true},
      {8, "4f49b0e27f0fd7c3e158ea8b64a6b3225de862aed4745483342ffbc789b60227", true},
      {9, "7aafc612011dbf95ff651fcc81d7dd503045184d02ed2342c75f7d4fc177285b", true},
      {10, "b3f1e7772a569b71650ce0c1c1486f4eb34395c8e16430a05ead76a56cd62432", true},
      {11, "2470b44be9e7ffc33ea3adbd3036dcd50dd0f72d298d21e03ca1d6832b6b4e2c", true},
      {12, "05725e13f1ca8f4c875f69b162e9237c96d9c3d27107ebec7ec5fb0b36a65e99", true},
  };
  return kProtocols;
}

inline std::optional<ContractProtocolSpec> lookup_contract_protocol(int version) {
  for (const auto& entry : contract_protocols()) {
    if (entry.version == version) return entry;
  }
  return std::nullopt;
}

inline std::optional<ContractProtocolSpec> lookup_contract_protocol_by_digest(std::string_view digest) {
  for (const auto& entry : contract_protocols()) {
    if (entry.digest == digest) return entry;
  }
  return std::nullopt;
}

inline const ContractProtocolSpec& current_contract_protocol() {
  for (const auto& entry : contract_protocols()) {
    if (entry.version == kCurrentContractProtocol) return entry;
  }
  throw std::logic_error("Current contract protocol missing from generated table.");
}

inline const ContractProtocolSpec& sdk_default_contract_protocol() {
  for (const auto& entry : contract_protocols()) {
    if (entry.version == kSdkContractProtocol) return entry;
  }
  throw std::logic_error("SDK default contract protocol missing from generated table.");
}

enum class ErrorCode : std::size_t {
  AclListFull,
  AgentBusy,
  AgentControlTimeout,
  AgentControlUnsupported,
  AgentExecutionNotActive,
  AgentOutputDisabled,
  AgentProfileBindingRequiresRepublish,
  AgentProfileInvalid,
  AgentProfileVersionStale,
  AgentVerbatimSpeechUnsupported,
  AppSessionClosed,
  AppSessionExpired,
  AppSessionRevoked,
  ApplicationIncompatible,
  ApplicationRequirementsMissing,
  ArtifactNotFound,
  ArtifactUnavailable,
  AudioFormatUnsupported,
  AuthenticationRequired,
  AuthorityRevisionExhausted,
  BillingProductUnavailable,
  BillingProviderUnavailable,
  BillingRefundExceedsRemaining,
  BoardNotEnabled,
  BudgetExceeded,
  CapabilityAuthorityUnavailable,
  CapabilityEvidenceInvalid,
  CapabilityNotEnabled,
  CapabilityRegistryMismatch,
  CapabilityRevisionConflict,
  CapacityBusy,
  CapacityExceeded,
  CatalogDraftStale,
  ClientAudioCaptureFailed,
  ClientBufferOverflow,
  ClientDeviceNotFound,
  ClientNetworkUnavailable,
  ClientNoMemory,
  ClientPermissionDenied,
  ConsentDenied,
  ConsentRequestMismatch,
  ConsentRequired,
  ContentBlocked,
  CredentialExpired,
  CredentialRevoked,
  DelegationExpired,
  DelegationRequired,
  DelegationRevoked,
  DelegationScopeExceeded,
  DeviceAlreadyClaimed,
  DeviceCapabilityReportMissing,
  DeviceCapabilityReportStale,
  DeviceCapabilityUnavailable,
  DeviceConfigurationInvalid,
  DeviceConfigurationVersionStale,
  DeviceRevoked,
  DeviceToolRevisionStale,
  FrameInvalid,
  FrameTooLarge,
  GrantMissing,
  HeartbeatTimeout,
  IdempotencyConflict,
  MemoryBackendUnavailable,
  MemoryConfigInvalid,
  MemoryConfigUnsupported,
  MessageIdConflict,
  MessageInvalid,
  NoActiveTurn,
  NoSpeech,
  OauthClientNotAllowed,
  OauthResourceInvalid,
  OrderQuoteStale,
  OrderRevisionStale,
  PairingCodeInvalid,
  PairingSessionExpired,
  ParticipantLimitReached,
  PrincipalSuspended,
  ProjectEnvironmentMismatch,
  ProtocolSequenceConflict,
  ProtocolVersionUnsupported,
  ProviderAuthenticationFailed,
  ProviderInvalidResponse,
  ProviderRateLimited,
  ProviderTimeout,
  ProviderUnavailable,
  QuotaExceeded,
  RateLimited,
  ReservationFailed,
  ResourceBusy,
  ResourceNotFound,
  ResourceOwnerMismatch,
  ResourceStateInvalid,
  ResumeStateExpired,
  RoomClosed,
  SandboxNotConfigured,
  SequenceGap,
  ServiceUnavailable,
  SignalNotFound,
  SourceNotFound,
  TaskCancelled,
  TaskInputInvalid,
  TaskNotFound,
  TaskProfileInputUnsupported,
  TaskTimeout,
  TicketConsumed,
  TicketExpired,
  TicketInvalid,
  TokenAudienceInvalid,
  TokenExpired,
  TokenInvalid,
  UnsupportedContent,
  UsagePipelineUnavailable,
  VisitorBusy
};

struct ErrorCodeMetadata {
  ErrorCode code{};
  std::string_view wire_code{};
  std::string_view category{};
  std::optional<int> http_status{std::nullopt};
  bool retryable{};
};

inline const std::vector<ErrorCodeMetadata>& all_error_codes() {
  static const std::vector<ErrorCodeMetadata> kErrors = {
      {ErrorCode::AclListFull, "acl_list_full", "resource", 409, false},
      {ErrorCode::AgentBusy, "agent_busy", "resource", 409, true},
      {ErrorCode::AgentControlTimeout, "agent_control_timeout", "task_provider", 504, true},
      {ErrorCode::AgentControlUnsupported, "agent_control_unsupported", "resource", 409, false},
      {ErrorCode::AgentExecutionNotActive, "agent_execution_not_active", "resource", 409, false},
      {ErrorCode::AgentOutputDisabled, "agent_output_disabled", "resource", 409, false},
      {ErrorCode::AgentProfileBindingRequiresRepublish, "agent_profile_binding_requires_republish", "resource", 409, false},
      {ErrorCode::AgentProfileInvalid, "agent_profile_invalid", "validation", 422, false},
      {ErrorCode::AgentProfileVersionStale, "agent_profile_version_stale", "resource", 409, false},
      {ErrorCode::AgentVerbatimSpeechUnsupported, "agent_verbatim_speech_unsupported", "resource", 409, false},
      {ErrorCode::AppSessionClosed, "app_session_closed", "resource", 409, false},
      {ErrorCode::AppSessionExpired, "app_session_expired", "resource", 410, false},
      {ErrorCode::AppSessionRevoked, "app_session_revoked", "authorization", 403, false},
      {ErrorCode::ApplicationIncompatible, "application_incompatible", "resource", 409, false},
      {ErrorCode::ApplicationRequirementsMissing, "application_requirements_missing", "resource", 409, false},
      {ErrorCode::ArtifactNotFound, "artifact_not_found", "resource", 404, false},
      {ErrorCode::ArtifactUnavailable, "artifact_unavailable", "resource", 409, false},
      {ErrorCode::AudioFormatUnsupported, "audio_format_unsupported", "protocol", 415, false},
      {ErrorCode::AuthenticationRequired, "authentication_required", "authentication", 401, false},
      {ErrorCode::AuthorityRevisionExhausted, "authority_revision_exhausted", "resource", 409, false},
      {ErrorCode::BillingProductUnavailable, "billing_product_unavailable", "resource", 404, false},
      {ErrorCode::BillingProviderUnavailable, "billing_provider_unavailable", "task_provider", 503, true},
      {ErrorCode::BillingRefundExceedsRemaining, "billing_refund_exceeds_remaining", "resource", 409, false},
      {ErrorCode::BoardNotEnabled, "board_not_enabled", "authorization", 403, false},
      {ErrorCode::BudgetExceeded, "budget_exceeded", "quota_rate", 429, false},
      {ErrorCode::CapabilityAuthorityUnavailable, "capability_authority_unavailable", "resource", 503, true},
      {ErrorCode::CapabilityEvidenceInvalid, "capability_evidence_invalid", "resource", 409, false},
      {ErrorCode::CapabilityNotEnabled, "capability_not_enabled", "resource", 403, false},
      {ErrorCode::CapabilityRegistryMismatch, "capability_registry_mismatch", "protocol", 409, false},
      {ErrorCode::CapabilityRevisionConflict, "capability_revision_conflict", "resource", 409, false},
      {ErrorCode::CapacityBusy, "capacity_busy", "quota_rate", 429, true},
      {ErrorCode::CapacityExceeded, "capacity_exceeded", "resource", 409, false},
      {ErrorCode::CatalogDraftStale, "catalog_draft_stale", "resource", 409, false},
      {ErrorCode::ClientAudioCaptureFailed, "client_audio_capture_failed", "client_esp32", std::nullopt, true},
      {ErrorCode::ClientBufferOverflow, "client_buffer_overflow", "client_esp32", std::nullopt, false},
      {ErrorCode::ClientDeviceNotFound, "client_device_not_found", "client_esp32", std::nullopt, false},
      {ErrorCode::ClientNetworkUnavailable, "client_network_unavailable", "client_esp32", std::nullopt, true},
      {ErrorCode::ClientNoMemory, "client_no_memory", "client_esp32", std::nullopt, false},
      {ErrorCode::ClientPermissionDenied, "client_permission_denied", "client_esp32", std::nullopt, false},
      {ErrorCode::ConsentDenied, "consent_denied", "agent", 403, false},
      {ErrorCode::ConsentRequestMismatch, "consent_request_mismatch", "agent", 409, false},
      {ErrorCode::ConsentRequired, "consent_required", "agent", 409, false},
      {ErrorCode::ContentBlocked, "content_blocked", "task_provider", 422, false},
      {ErrorCode::CredentialExpired, "credential_expired", "authentication", 401, false},
      {ErrorCode::CredentialRevoked, "credential_revoked", "authentication", 401, false},
      {ErrorCode::DelegationExpired, "delegation_expired", "agent", 410, false},
      {ErrorCode::DelegationRequired, "delegation_required", "agent", 403, false},
      {ErrorCode::DelegationRevoked, "delegation_revoked", "agent", 403, false},
      {ErrorCode::DelegationScopeExceeded, "delegation_scope_exceeded", "agent", 403, false},
      {ErrorCode::DeviceAlreadyClaimed, "device_already_claimed", "resource", 409, false},
      {ErrorCode::DeviceCapabilityReportMissing, "device_capability_report_missing", "resource", 409, false},
      {ErrorCode::DeviceCapabilityReportStale, "device_capability_report_stale", "resource", 409, false},
      {ErrorCode::DeviceCapabilityUnavailable, "device_capability_unavailable", "resource", 409, false},
      {ErrorCode::DeviceConfigurationInvalid, "device_configuration_invalid", "validation", 422, false},
      {ErrorCode::DeviceConfigurationVersionStale, "device_configuration_version_stale", "resource", 409, false},
      {ErrorCode::DeviceRevoked, "device_revoked", "authorization", 403, false},
      {ErrorCode::DeviceToolRevisionStale, "device_tool_revision_stale", "resource", 409, false},
      {ErrorCode::FrameInvalid, "frame_invalid", "protocol", 400, false},
      {ErrorCode::FrameTooLarge, "frame_too_large", "protocol", 413, false},
      {ErrorCode::GrantMissing, "grant_missing", "authorization", 403, false},
      {ErrorCode::HeartbeatTimeout, "heartbeat_timeout", "protocol", 408, true},
      {ErrorCode::IdempotencyConflict, "idempotency_conflict", "request", 409, false},
      {ErrorCode::MemoryBackendUnavailable, "memory_backend_unavailable", "validation", 422, false},
      {ErrorCode::MemoryConfigInvalid, "memory_config_invalid", "validation", 422, false},
      {ErrorCode::MemoryConfigUnsupported, "memory_config_unsupported", "validation", 422, false},
      {ErrorCode::MessageIdConflict, "message_id_conflict", "protocol", 409, false},
      {ErrorCode::MessageInvalid, "message_invalid", "protocol", 400, false},
      {ErrorCode::NoActiveTurn, "no_active_turn", "resource", 409, false},
      {ErrorCode::NoSpeech, "no_speech", "task_provider", 422, false},
      {ErrorCode::OauthClientNotAllowed, "oauth_client_not_allowed", "agent", 403, false},
      {ErrorCode::OauthResourceInvalid, "oauth_resource_invalid", "agent", 401, false},
      {ErrorCode::OrderQuoteStale, "order_quote_stale", "resource", 409, false},
      {ErrorCode::OrderRevisionStale, "order_revision_stale", "resource", 409, false},
      {ErrorCode::PairingCodeInvalid, "pairing_code_invalid", "validation", 400, false},
      {ErrorCode::PairingSessionExpired, "pairing_session_expired", "resource", 410, false},
      {ErrorCode::ParticipantLimitReached, "participant_limit_reached", "resource", 409, false},
      {ErrorCode::PrincipalSuspended, "principal_suspended", "authorization", 403, false},
      {ErrorCode::ProjectEnvironmentMismatch, "project_environment_mismatch", "authorization", 403, false},
      {ErrorCode::ProtocolSequenceConflict, "protocol_sequence_conflict", "protocol", 409, false},
      {ErrorCode::ProtocolVersionUnsupported, "protocol_version_unsupported", "protocol", 400, false},
      {ErrorCode::ProviderAuthenticationFailed, "provider_authentication_failed", "task_provider", 502, false},
      {ErrorCode::ProviderInvalidResponse, "provider_invalid_response", "task_provider", 502, true},
      {ErrorCode::ProviderRateLimited, "provider_rate_limited", "task_provider", 503, true},
      {ErrorCode::ProviderTimeout, "provider_timeout", "task_provider", 504, true},
      {ErrorCode::ProviderUnavailable, "provider_unavailable", "task_provider", 503, true},
      {ErrorCode::QuotaExceeded, "quota_exceeded", "quota_rate", 429, false},
      {ErrorCode::RateLimited, "rate_limited", "quota_rate", 429, true},
      {ErrorCode::ReservationFailed, "reservation_failed", "quota_rate", 409, true},
      {ErrorCode::ResourceBusy, "resource_busy", "client_esp32", std::nullopt, true},
      {ErrorCode::ResourceNotFound, "resource_not_found", "resource", 404, false},
      {ErrorCode::ResourceOwnerMismatch, "resource_owner_mismatch", "authorization", 403, false},
      {ErrorCode::ResourceStateInvalid, "resource_state_invalid", "resource", 409, false},
      {ErrorCode::ResumeStateExpired, "resume_state_expired", "protocol", 410, false},
      {ErrorCode::RoomClosed, "room_closed", "resource", 409, false},
      {ErrorCode::SandboxNotConfigured, "sandbox_not_configured", "resource", 503, false},
      {ErrorCode::SequenceGap, "sequence_gap", "protocol", 409, true},
      {ErrorCode::ServiceUnavailable, "service_unavailable", "resource", 503, true},
      {ErrorCode::SignalNotFound, "signal_not_found", "resource", 404, false},
      {ErrorCode::SourceNotFound, "source_not_found", "resource", 404, false},
      {ErrorCode::TaskCancelled, "task_cancelled", "task_provider", 409, false},
      {ErrorCode::TaskInputInvalid, "task_input_invalid", "validation", 422, false},
      {ErrorCode::TaskNotFound, "task_not_found", "resource", 404, false},
      {ErrorCode::TaskProfileInputUnsupported, "task_profile_input_unsupported", "validation", 422, false},
      {ErrorCode::TaskTimeout, "task_timeout", "task_provider", 504, true},
      {ErrorCode::TicketConsumed, "ticket_consumed", "authentication", 409, false},
      {ErrorCode::TicketExpired, "ticket_expired", "authentication", 401, false},
      {ErrorCode::TicketInvalid, "ticket_invalid", "authentication", 401, false},
      {ErrorCode::TokenAudienceInvalid, "token_audience_invalid", "authentication", 401, false},
      {ErrorCode::TokenExpired, "token_expired", "authentication", 401, false},
      {ErrorCode::TokenInvalid, "token_invalid", "authentication", 401, false},
      {ErrorCode::UnsupportedContent, "unsupported_content", "request", 409, false},
      {ErrorCode::UsagePipelineUnavailable, "usage_pipeline_unavailable", "quota_rate", 503, true},
      {ErrorCode::VisitorBusy, "visitor_busy", "quota_rate", 429, false},
  };
  return kErrors;
}

inline std::optional<ErrorCodeMetadata> lookup_error_code(ErrorCode code) {
  const auto idx = static_cast<std::size_t>(code);
  const auto& items = all_error_codes();
  if (idx >= items.size()) return std::nullopt;
  return items[idx];
}

inline std::optional<ErrorCodeMetadata> lookup_error_code_by_wire_code(std::string_view wire_code) {
  const auto& items = all_error_codes();
  const auto it = std::lower_bound(
      items.begin(),
      items.end(),
      wire_code,
      [](const ErrorCodeMetadata& entry, std::string_view needle) { return entry.wire_code < needle; });
  if (it == items.end() || it->wire_code != wire_code) return std::nullopt;
  return *it;
}

enum class HttpMethod {
  Get,
  Post,
  Put,
  Patch,
  Delete,
  Head,
  Options,
  Trace
};

inline constexpr std::string_view http_method_to_string(HttpMethod method) noexcept {
  switch (method) {
    case HttpMethod::Get: return "GET";
    case HttpMethod::Post: return "POST";
    case HttpMethod::Put: return "PUT";
    case HttpMethod::Patch: return "PATCH";
    case HttpMethod::Delete: return "DELETE";
    case HttpMethod::Head: return "HEAD";
    case HttpMethod::Options: return "OPTIONS";
    case HttpMethod::Trace: return "TRACE";
  }
  return "GET";
}

enum class AuthMode {
  Bearer,
  Anonymous,
  DeviceSecret,
  ProvisioningCode
};

enum class IdempotencyMode {
  Required,
  Optional,
  None
};

enum class OperationId : std::size_t {
  AcceptMerchantOrder,
  AcceptOrganizationInvitation,
  ApproveAgentSandboxAction,
  ArchiveAgentDefinition,
  ArchiveProject,
  AuthorizeIntegrationConnection,
  CancelMerchantOrder,
  CancelTask,
  ClaimDevicePairingSession,
  ClearAgentDefinitionBrainSecret,
  CloseAppSession,
  CloseRoom,
  CompleteMerchantOrder,
  CreateAgentDefinition,
  CreateAgentExecution,
  CreateAgentSandboxSession,
  CreateAppSession,
  CreateApplication,
  CreateCallSummary,
  CreateCatalog,
  CreateConsentRequest,
  CreateContextSnapshot,
  CreateCredential,
  CreateDelegation,
  CreateDevice,
  CreateDevicePairingSession,
  CreateDeviceProvisioningSession,
  CreateIntegrationConnection,
  CreateMerchantOrder,
  CreateOrganization,
  CreateOrganizationInvitation,
  CreateOrganizationMembership,
  CreateProject,
  CreateRtcConnection,
  CreateRealtimeConnection,
  CreateRoom,
  CreateRoomInvitation,
  CreateRoomInvitationConnection,
  CreateSource,
  CreateStandingDelegation,
  CreateTask,
  CreateVoiceWidget,
  CreateVoiceWidgetCall,
  CreateWebhookEndpoint,
  DecideConsentRequest,
  DeleteWebhookEndpoint,
  DisableInbox,
  DisableWebhookEndpoint,
  EnableInbox,
  EnableWebhookEndpoint,
  EndRtcPublication,
  EvaluateApplicationCompatibility,
  ExchangeDeviceAccessToken,
  ExchangeDeviceProvisioningCode,
  GetAction,
  GetAgentDefinition,
  GetAgentExecution,
  GetAgentSandboxSession,
  GetAppSession,
  GetAppSessionCapabilities,
  GetApplication,
  GetApplicationRequirements,
  GetArtifact,
  GetBillingBalance,
  GetBillingOrder,
  GetCapability,
  GetCatalog,
  GetConsentRequest,
  GetContextSnapshot,
  GetCredential,
  GetCurrentCredential,
  GetCurrentUser,
  GetDelegation,
  GetDeveloperLogTimeline,
  GetDevice,
  GetDeviceAgentCall,
  GetDeviceConfigurationOptions,
  GetDeviceConfigurationOverrides,
  GetDeviceFlashConfiguration,
  GetEffectiveDeviceConfiguration,
  GetEnvironmentDeviceConfiguration,
  GetIntegrationConnection,
  GetMerchantOrder,
  GetOrganization,
  GetOrganizationDeviceConfiguration,
  GetOwnDeviceConfiguration,
  GetPayOrder,
  GetProject,
  GetProjectDeviceConfiguration,
  GetPublishedCatalog,
  GetRtcConnection,
  GetRtcConnectionPresence,
  GetRtcMediaKeys,
  GetRealtimeCapabilities,
  GetRoom,
  GetSource,
  GetTask,
  GetUsageSummary,
  GetVoiceWidget,
  GetVoiceWidgetPublicConfig,
  GetWebhookEndpoint,
  GrantAgentCallVisitorContentConsent,
  GrantVisitorContentConsent,
  JoinAgentCall,
  ListActions,
  ListAgentDefinitionVersions,
  ListAgentDefinitions,
  ListApplications,
  ListArtifacts,
  ListBillingDocuments,
  ListBillingOrders,
  ListBillingProducts,
  ListCapabilities,
  ListCatalogs,
  ListCredentials,
  ListDelegations,
  ListDeveloperLogs,
  ListDevices,
  ListInboxBindings,
  ListIntegrationConnections,
  ListMerchantOrders,
  ListMyDevices,
  ListOrganizationInvitations,
  ListOrganizationMemberships,
  ListOrganizations,
  ListProjectEnvironments,
  ListProjects,
  ListRoomParticipants,
  ListRoomSignals,
  ListRooms,
  ListSources,
  ListStandingDelegations,
  ListTasks,
  ListUsageEvents,
  ListVoiceWidgetUsageEvents,
  ListVoiceWidgets,
  ListWebhookEndpoints,
  LookupDevicePairingSession,
  MarkMerchantOrderReady,
  OpenPayOrder,
  PollDevicePairingSession,
  PublishCatalog,
  PublishDeviceCapabilities,
  PublishDeviceRpcMethods,
  PublishVoiceWidget,
  QuoteMerchantOrder,
  RegisterAgentCallApplication,
  ReplaceApplicationRequirements,
  ReplaceCatalogDraft,
  ReplaceDeviceConfigurationOverrides,
  ReplaceEnvironmentDeviceConfiguration,
  ReplaceMerchantOrderLines,
  ReplaceOrganizationDeviceConfiguration,
  ReplaceProjectDeviceConfiguration,
  RequestMerchantOrderPayment,
  ResumeRealtimeConnection,
  RetainCallContent,
  RevokeAgentCallApplication,
  RevokeAppSession,
  RevokeApplication,
  RevokeCredential,
  RevokeDelegation,
  RevokeDevice,
  RevokeIntegrationConnection,
  RevokeOrganizationInvitation,
  RevokeRtcConnection,
  RevokeRoomInvitation,
  RevokeStandingDelegation,
  RevokeVoiceWidget,
  RotateCredential,
  RotateDeviceCredential,
  RotateInboxCredentials,
  RotateWebhookEndpointSecret,
  SayAgentExecution,
  SetAgentDefinitionBrainSecret,
  SetCatalogAvailability,
  StartAgentCall,
  StartDeviceAgentCall,
  StopAgentExecution,
  StopAgentSandboxSession,
  SubmitMerchantOrder,
  UpdateAgentDefinition,
  UpdateApplication,
  UpdateCurrentUser,
  UpdateDevice,
  UpdateOrganization,
  UpdateProject,
  UpdateVoiceWidget,
  UpdateWebhookEndpoint,
  UpgradeOrganizationToEnterprise,
  WithdrawAgentCallVisitorContentConsent,
  WithdrawCallContent,
  WithdrawVisitorContentConsent
};

struct OperationSpec {
  OperationId id{};
  std::string_view wire_id{};
  HttpMethod method{HttpMethod::Get};
  std::string_view path{};
  AuthMode auth{AuthMode::Bearer};
  IdempotencyMode idempotency{IdempotencyMode::None};
  int minimum_protocol{1};
  bool admits_registry_digest{false};
  bool is_device_principal{false};
  bool has_request_body{false};
  std::vector<std::string_view> path_params{};
  std::vector<std::string_view> query_params{};
  std::string_view summary{};
};

inline const std::vector<OperationSpec>& all_operations() {
  static const std::vector<OperationSpec> kOperations = {
      {
          OperationId::AcceptMerchantOrder,
          "acceptMerchantOrder",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/accept",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          false,
          {"merchant_order_id"},
          {},
          "Accept a Merchant Order"
      },
      {
          OperationId::AcceptOrganizationInvitation,
          "acceptOrganizationInvitation",
          HttpMethod::Post,
          "/v1/organization-invitations/accept",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Accept a member invitation as the signed-in user"
      },
      {
          OperationId::ApproveAgentSandboxAction,
          "approveAgentSandboxAction",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-sandbox-sessions/{agent_sandbox_session_id}/actions",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          false,
          false,
          true,
          {"room_id", "agent_sandbox_session_id"},
          {},
          "Approve Agent sandbox action"
      },
      {
          OperationId::ArchiveAgentDefinition,
          "archiveAgentDefinition",
          HttpMethod::Post,
          "/v1/agent-definitions/{agent_definition_id}/archive",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"agent_definition_id"},
          {},
          "Archive an Agent Definition"
      },
      {
          OperationId::ArchiveProject,
          "archiveProject",
          HttpMethod::Post,
          "/v1/projects/{project_id}/archive",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"project_id"},
          {},
          "Draft archiveProject"
      },
      {
          OperationId::AuthorizeIntegrationConnection,
          "authorizeIntegrationConnection",
          HttpMethod::Post,
          "/v1/integration-connections/{integration_connection_id}/authorize",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"integration_connection_id"},
          {},
          "Complete a pending integration connection with the provider's authorization code"
      },
      {
          OperationId::CancelMerchantOrder,
          "cancelMerchantOrder",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/cancel",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"merchant_order_id"},
          {},
          "Cancel a Merchant Order"
      },
      {
          OperationId::CancelTask,
          "cancelTask",
          HttpMethod::Post,
          "/v1/tasks/{task_id}/cancel",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"task_id"},
          {},
          "Cancel one non-terminal Task"
      },
      {
          OperationId::ClaimDevicePairingSession,
          "claimDevicePairingSession",
          HttpMethod::Post,
          "/v1/device-pairings/claim",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          7,
          true,
          false,
          true,
          {},
          {},
          "Claim a pending device pairing session"
      },
      {
          OperationId::ClearAgentDefinitionBrainSecret,
          "clearAgentDefinitionBrainSecret",
          HttpMethod::Delete,
          "/v1/agent-definitions/{agent_definition_id}/brain-secret",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"agent_definition_id"},
          {},
          "Clear Agent Definition brain secret"
      },
      {
          OperationId::CloseAppSession,
          "closeAppSession",
          HttpMethod::Post,
          "/v1/app-sessions/{app_session_id}/close",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"app_session_id"},
          {},
          "closeAppSession"
      },
      {
          OperationId::CloseRoom,
          "closeRoom",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/close",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"room_id"},
          {},
          "Close a Room and terminalize its realtime children"
      },
      {
          OperationId::CompleteMerchantOrder,
          "completeMerchantOrder",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/complete",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          false,
          {"merchant_order_id"},
          {},
          "Complete a Merchant Order"
      },
      {
          OperationId::CreateAgentDefinition,
          "createAgentDefinition",
          HttpMethod::Post,
          "/v1/agent-definitions",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {},
          {},
          "Create an Agent Definition"
      },
      {
          OperationId::CreateAgentExecution,
          "createAgentExecution",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-executions",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"room_id"},
          {},
          "Create explicit Agent execution"
      },
      {
          OperationId::CreateAgentSandboxSession,
          "createAgentSandboxSession",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-sandbox-sessions",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          false,
          false,
          true,
          {"room_id"},
          {},
          "Start Agent sandbox session"
      },
      {
          OperationId::CreateAppSession,
          "createAppSession",
          HttpMethod::Post,
          "/v1/app-sessions",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "createAppSession"
      },
      {
          OperationId::CreateApplication,
          "createApplication",
          HttpMethod::Post,
          "/v1/applications",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Create a Project-owned Application"
      },
      {
          OperationId::CreateCallSummary,
          "createCallSummary",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-executions/{agent_execution_id}/summary",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          true,
          false,
          true,
          {"room_id", "agent_execution_id"},
          {},
          "Create call summary"
      },
      {
          OperationId::CreateCatalog,
          "createCatalog",
          HttpMethod::Post,
          "/v1/catalogs",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Create a Catalog"
      },
      {
          OperationId::CreateConsentRequest,
          "createConsentRequest",
          HttpMethod::Post,
          "/v1/consent-requests",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          true,
          false,
          true,
          {},
          {},
          "createConsentRequest"
      },
      {
          OperationId::CreateContextSnapshot,
          "createContextSnapshot",
          HttpMethod::Post,
          "/v1/context-snapshots",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Create bounded immutable private context in one Project Environment"
      },
      {
          OperationId::CreateCredential,
          "createCredential",
          HttpMethod::Post,
          "/v1/credentials",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Create a Service Principal credential"
      },
      {
          OperationId::CreateDelegation,
          "createDelegation",
          HttpMethod::Post,
          "/v1/delegations",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          true,
          false,
          true,
          {},
          {},
          "createDelegation"
      },
      {
          OperationId::CreateDevice,
          "createDevice",
          HttpMethod::Post,
          "/v1/devices",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          true,
          false,
          true,
          {},
          {},
          "Draft createDevice"
      },
      {
          OperationId::CreateDevicePairingSession,
          "createDevicePairingSession",
          HttpMethod::Post,
          "/v1/device-pairings",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          7,
          true,
          false,
          true,
          {},
          {},
          "Start a device pairing session"
      },
      {
          OperationId::CreateDeviceProvisioningSession,
          "createDeviceProvisioningSession",
          HttpMethod::Post,
          "/v1/devices/{device_id}/provisioning-sessions",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"device_id"},
          {},
          "Draft createDeviceProvisioningSession"
      },
      {
          OperationId::CreateIntegrationConnection,
          "createIntegrationConnection",
          HttpMethod::Post,
          "/v1/integration-connections",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Start an integration connection to a provider"
      },
      {
          OperationId::CreateMerchantOrder,
          "createMerchantOrder",
          HttpMethod::Post,
          "/v1/merchant-orders",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Create a Merchant Order"
      },
      {
          OperationId::CreateOrganization,
          "createOrganization",
          HttpMethod::Post,
          "/v1/organizations",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Draft createOrganization"
      },
      {
          OperationId::CreateOrganizationInvitation,
          "createOrganizationInvitation",
          HttpMethod::Post,
          "/v1/organizations/{organization_id}/invitations",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"organization_id"},
          {},
          "Invite a member to an enterprise Organization"
      },
      {
          OperationId::CreateOrganizationMembership,
          "createOrganizationMembership",
          HttpMethod::Post,
          "/v1/organizations/{organization_id}/memberships",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"organization_id"},
          {},
          "Draft createOrganizationMembership"
      },
      {
          OperationId::CreateProject,
          "createProject",
          HttpMethod::Post,
          "/v1/projects",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Draft createProject"
      },
      {
          OperationId::CreateRtcConnection,
          "createRTCConnection",
          HttpMethod::Post,
          "/v1/rtc/connections",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          true,
          false,
          true,
          {},
          {},
          "create RTC connection"
      },
      {
          OperationId::CreateRealtimeConnection,
          "createRealtimeConnection",
          HttpMethod::Post,
          "/v1/realtime/connections",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Create a short-lived single-use Realtime connection ticket"
      },
      {
          OperationId::CreateRoom,
          "createRoom",
          HttpMethod::Post,
          "/v1/rooms",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Create a Room"
      },
      {
          OperationId::CreateRoomInvitation,
          "createRoomInvitation",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/invitations",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"room_id"},
          {},
          "Invite guests to a Room by a revocable join link"
      },
      {
          OperationId::CreateRoomInvitationConnection,
          "createRoomInvitationConnection",
          HttpMethod::Post,
          "/v1/room-invitations/connections",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Join a Room as a guest by an invitation"
      },
      {
          OperationId::CreateSource,
          "createSource",
          HttpMethod::Post,
          "/v1/sources",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Register a semantic signal origin in one Project Environment"
      },
      {
          OperationId::CreateStandingDelegation,
          "createStandingDelegation",
          HttpMethod::Post,
          "/v1/devices/{device_id}/standing-delegations",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"device_id"},
          {},
          "createStandingDelegation"
      },
      {
          OperationId::CreateTask,
          "createTask",
          HttpMethod::Post,
          "/v1/tasks",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Create a bounded dictation Task from typed inputs"
      },
      {
          OperationId::CreateVoiceWidget,
          "createVoiceWidget",
          HttpMethod::Post,
          "/v1/voice-widgets",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Create a Voice Widget"
      },
      {
          OperationId::CreateVoiceWidgetCall,
          "createVoiceWidgetCall",
          HttpMethod::Post,
          "/v1/voice-widgets/{voice_widget_id}/calls",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"voice_widget_id"},
          {},
          "Start a call from a Voice Widget"
      },
      {
          OperationId::CreateWebhookEndpoint,
          "createWebhookEndpoint",
          HttpMethod::Post,
          "/v1/webhook-endpoints",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {},
          {},
          "Create a webhook endpoint"
      },
      {
          OperationId::DecideConsentRequest,
          "decideConsentRequest",
          HttpMethod::Post,
          "/v1/consent-requests/{consent_request_id}/decision",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          true,
          false,
          true,
          {"consent_request_id"},
          {},
          "decideConsentRequest"
      },
      {
          OperationId::DeleteWebhookEndpoint,
          "deleteWebhookEndpoint",
          HttpMethod::Delete,
          "/v1/webhook-endpoints/{webhook_endpoint_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"webhook_endpoint_id"},
          {},
          "Delete a webhook endpoint"
      },
      {
          OperationId::DisableInbox,
          "disableInbox",
          HttpMethod::Post,
          "/v1/inbox/disable",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          false,
          false,
          true,
          {},
          {},
          "Disable Inbox"
      },
      {
          OperationId::DisableWebhookEndpoint,
          "disableWebhookEndpoint",
          HttpMethod::Post,
          "/v1/webhook-endpoints/{webhook_endpoint_id}/disable",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"webhook_endpoint_id"},
          {},
          "Disable a webhook endpoint"
      },
      {
          OperationId::EnableInbox,
          "enableInbox",
          HttpMethod::Post,
          "/v1/inbox/enable",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          false,
          false,
          true,
          {},
          {},
          "Enable Inbox"
      },
      {
          OperationId::EnableWebhookEndpoint,
          "enableWebhookEndpoint",
          HttpMethod::Post,
          "/v1/webhook-endpoints/{webhook_endpoint_id}/enable",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"webhook_endpoint_id"},
          {},
          "Enable a webhook endpoint"
      },
      {
          OperationId::EndRtcPublication,
          "endRTCPublication",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/rtc/publications/{publication_id}/end",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"room_id", "publication_id"},
          {},
          "request RTC publication end"
      },
      {
          OperationId::EvaluateApplicationCompatibility,
          "evaluateApplicationCompatibility",
          HttpMethod::Get,
          "/v1/applications/{application_id}/compatibility",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"application_id"},
          {"device_id", "environment_id", "expected_requirement_revision"},
          "evaluateApplicationCompatibility"
      },
      {
          OperationId::ExchangeDeviceAccessToken,
          "exchangeDeviceAccessToken",
          HttpMethod::Post,
          "/v1/device-access-tokens",
          AuthMode::DeviceSecret,
          IdempotencyMode::Required,
          1,
          false,
          true,
          true,
          {},
          {},
          "Exchange a Device secret for a short-lived Control API access token"
      },
      {
          OperationId::ExchangeDeviceProvisioningCode,
          "exchangeDeviceProvisioningCode",
          HttpMethod::Post,
          "/v1/device-provisioning/exchange",
          AuthMode::ProvisioningCode,
          IdempotencyMode::Required,
          1,
          false,
          true,
          true,
          {},
          {},
          "Draft exchangeDeviceProvisioningCode"
      },
      {
          OperationId::GetAction,
          "getAction",
          HttpMethod::Get,
          "/v1/actions/{action_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"action_id"},
          {},
          "Get a canonical action available to the principal"
      },
      {
          OperationId::GetAgentDefinition,
          "getAgentDefinition",
          HttpMethod::Get,
          "/v1/agent-definitions/{agent_definition_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          6,
          true,
          false,
          false,
          {"agent_definition_id"},
          {},
          "Get an Agent Definition"
      },
      {
          OperationId::GetAgentExecution,
          "getAgentExecution",
          HttpMethod::Get,
          "/v1/rooms/{room_id}/agent-executions/{agent_execution_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"room_id", "agent_execution_id"},
          {},
          "Read Agent execution"
      },
      {
          OperationId::GetAgentSandboxSession,
          "getAgentSandboxSession",
          HttpMethod::Get,
          "/v1/rooms/{room_id}/agent-sandbox-sessions/{agent_sandbox_session_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"room_id", "agent_sandbox_session_id"},
          {},
          "Read Agent sandbox session"
      },
      {
          OperationId::GetAppSession,
          "getAppSession",
          HttpMethod::Get,
          "/v1/app-sessions/{app_session_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"app_session_id"},
          {},
          "getAppSession"
      },
      {
          OperationId::GetAppSessionCapabilities,
          "getAppSessionCapabilities",
          HttpMethod::Get,
          "/v1/app-sessions/{app_session_id}/capabilities",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"app_session_id"},
          {},
          "getAppSessionCapabilities"
      },
      {
          OperationId::GetApplication,
          "getApplication",
          HttpMethod::Get,
          "/v1/applications/{application_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"application_id"},
          {},
          "Get an Application"
      },
      {
          OperationId::GetApplicationRequirements,
          "getApplicationRequirements",
          HttpMethod::Get,
          "/v1/applications/{application_id}/requirements",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"application_id"},
          {},
          "getApplicationRequirements"
      },
      {
          OperationId::GetArtifact,
          "getArtifact",
          HttpMethod::Get,
          "/v1/artifacts/{artifact_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          2,
          true,
          false,
          false,
          {"artifact_id"},
          {},
          "Read call artifact"
      },
      {
          OperationId::GetBillingBalance,
          "getBillingBalance",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/billing/balance",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {},
          "Get the Organization's billing balance"
      },
      {
          OperationId::GetBillingOrder,
          "getBillingOrder",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/billing/orders/{order_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id", "order_id"},
          {},
          "Get one of the Organization's billing orders"
      },
      {
          OperationId::GetCapability,
          "getCapability",
          HttpMethod::Get,
          "/v1/capabilities/{capability_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"capability_id"},
          {},
          "Get a canonical capability"
      },
      {
          OperationId::GetCatalog,
          "getCatalog",
          HttpMethod::Get,
          "/v1/catalogs/{catalog_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"catalog_id"},
          {},
          "Get a Catalog"
      },
      {
          OperationId::GetConsentRequest,
          "getConsentRequest",
          HttpMethod::Get,
          "/v1/consent-requests/{consent_request_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          true,
          false,
          false,
          {"consent_request_id"},
          {},
          "getConsentRequest"
      },
      {
          OperationId::GetContextSnapshot,
          "getContextSnapshot",
          HttpMethod::Get,
          "/v1/context-snapshots/{context_snapshot_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"context_snapshot_id"},
          {},
          "Read independently authorized immutable context"
      },
      {
          OperationId::GetCredential,
          "getCredential",
          HttpMethod::Get,
          "/v1/credentials/{credential_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"credential_id"},
          {},
          "Get Service Principal credential metadata"
      },
      {
          OperationId::GetCurrentCredential,
          "getCurrentCredential",
          HttpMethod::Get,
          "/v1/me/credential",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {},
          "Get the presenting API key's own credential"
      },
      {
          OperationId::GetCurrentUser,
          "getCurrentUser",
          HttpMethod::Get,
          "/v1/me",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {},
          "Get the signed-in user"
      },
      {
          OperationId::GetDelegation,
          "getDelegation",
          HttpMethod::Get,
          "/v1/delegations/{delegation_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"delegation_id"},
          {},
          "getDelegation"
      },
      {
          OperationId::GetDeveloperLogTimeline,
          "getDeveloperLogTimeline",
          HttpMethod::Get,
          "/v1/logs/{request_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"request_id"},
          {},
          "Get the safe Developer Log timeline for one request"
      },
      {
          OperationId::GetDevice,
          "getDevice",
          HttpMethod::Get,
          "/v1/devices/{device_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          true,
          false,
          false,
          {"device_id"},
          {},
          "Draft getDevice"
      },
      {
          OperationId::GetDeviceAgentCall,
          "getDeviceAgentCall",
          HttpMethod::Get,
          "/v1/devices/{device_id}/agent-calls",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          true,
          false,
          {"device_id"},
          {},
          "Read a Device's Agent call"
      },
      {
          OperationId::GetDeviceConfigurationOptions,
          "getDeviceConfigurationOptions",
          HttpMethod::Get,
          "/v1/device-configuration/options",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {},
          {"environment_id", "project_id"},
          "Get the Device Configuration Options"
      },
      {
          OperationId::GetDeviceConfigurationOverrides,
          "getDeviceConfigurationOverrides",
          HttpMethod::Get,
          "/v1/devices/{device_id}/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"device_id"},
          {},
          "Get a Device's Configuration Overrides"
      },
      {
          OperationId::GetDeviceFlashConfiguration,
          "getDeviceFlashConfiguration",
          HttpMethod::Get,
          "/v1/devices/{device_id}/flash-configuration",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"device_id"},
          {"board", "nvs_layout"},
          "Get a Device's Flash Configuration"
      },
      {
          OperationId::GetEffectiveDeviceConfiguration,
          "getEffectiveDeviceConfiguration",
          HttpMethod::Get,
          "/v1/devices/{device_id}/device-configuration/effective",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"device_id"},
          {},
          "Get the Effective Device Configuration"
      },
      {
          OperationId::GetEnvironmentDeviceConfiguration,
          "getEnvironmentDeviceConfiguration",
          HttpMethod::Get,
          "/v1/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {},
          {"environment_id", "project_id"},
          "Get an Environment's Device Configuration"
      },
      {
          OperationId::GetIntegrationConnection,
          "getIntegrationConnection",
          HttpMethod::Get,
          "/v1/integration-connections/{integration_connection_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"integration_connection_id"},
          {},
          "Get an integration connection"
      },
      {
          OperationId::GetMerchantOrder,
          "getMerchantOrder",
          HttpMethod::Get,
          "/v1/merchant-orders/{merchant_order_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"merchant_order_id"},
          {},
          "Get a Merchant Order"
      },
      {
          OperationId::GetOrganization,
          "getOrganization",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {},
          "Draft getOrganization"
      },
      {
          OperationId::GetOrganizationDeviceConfiguration,
          "getOrganizationDeviceConfiguration",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"organization_id"},
          {},
          "Get an Organization's Device Configuration"
      },
      {
          OperationId::GetOwnDeviceConfiguration,
          "getOwnDeviceConfiguration",
          HttpMethod::Get,
          "/v1/devices/{device_id}/device-configuration/self",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          false,
          true,
          false,
          {"device_id"},
          {},
          "Get a Device's Own Effective Configuration"
      },
      {
          OperationId::GetPayOrder,
          "getPayOrder",
          HttpMethod::Get,
          "/v1/pay-orders/{pay_order_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"pay_order_id"},
          {},
          "Get a Pay Order"
      },
      {
          OperationId::GetProject,
          "getProject",
          HttpMethod::Get,
          "/v1/projects/{project_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"project_id"},
          {},
          "Draft getProject"
      },
      {
          OperationId::GetProjectDeviceConfiguration,
          "getProjectDeviceConfiguration",
          HttpMethod::Get,
          "/v1/projects/{project_id}/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"project_id"},
          {},
          "Get a Project's Device Configuration"
      },
      {
          OperationId::GetPublishedCatalog,
          "getPublishedCatalog",
          HttpMethod::Get,
          "/v1/catalogs/{catalog_id}/published",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"catalog_id"},
          {"version"},
          "Get a Published Catalog"
      },
      {
          OperationId::GetRtcConnection,
          "getRTCConnection",
          HttpMethod::Get,
          "/v1/rtc/connections/{connection_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"connection_id"},
          {},
          "read RTC connection"
      },
      {
          OperationId::GetRtcConnectionPresence,
          "getRTCConnectionPresence",
          HttpMethod::Get,
          "/v1/rtc/connections/{connection_id}/presence",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"connection_id"},
          {},
          "read RTC connection presence"
      },
      {
          OperationId::GetRtcMediaKeys,
          "getRTCMediaKeys",
          HttpMethod::Get,
          "/v1/rtc/connections/{connection_id}/media-keys",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          true,
          false,
          false,
          {"connection_id"},
          {},
          "read RTC media keys"
      },
      {
          OperationId::GetRealtimeCapabilities,
          "getRealtimeCapabilities",
          HttpMethod::Get,
          "/v1/realtime/capabilities",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {},
          "Read the canonical Realtime transport capabilities"
      },
      {
          OperationId::GetRoom,
          "getRoom",
          HttpMethod::Get,
          "/v1/rooms/{room_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"room_id"},
          {},
          "Get a Room"
      },
      {
          OperationId::GetSource,
          "getSource",
          HttpMethod::Get,
          "/v1/sources/{source_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"source_id"},
          {},
          "Get an authorized Source"
      },
      {
          OperationId::GetTask,
          "getTask",
          HttpMethod::Get,
          "/v1/tasks/{task_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"task_id"},
          {},
          "Get one Task"
      },
      {
          OperationId::GetUsageSummary,
          "getUsageSummary",
          HttpMethod::Get,
          "/v1/usage/summary",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"environment_id", "project_id"},
          "Get the canonical Usage summary for one Project Environment"
      },
      {
          OperationId::GetVoiceWidget,
          "getVoiceWidget",
          HttpMethod::Get,
          "/v1/voice-widgets/{voice_widget_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"voice_widget_id"},
          {},
          "Get a Voice Widget"
      },
      {
          OperationId::GetVoiceWidgetPublicConfig,
          "getVoiceWidgetPublicConfig",
          HttpMethod::Get,
          "/v1/voice-widgets/{voice_widget_id}/public-config",
          AuthMode::Anonymous,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"voice_widget_id"},
          {},
          "Get a Voice Widget's public settings"
      },
      {
          OperationId::GetWebhookEndpoint,
          "getWebhookEndpoint",
          HttpMethod::Get,
          "/v1/webhook-endpoints/{webhook_endpoint_id}",
          AuthMode::Bearer,
          IdempotencyMode::None,
          6,
          true,
          false,
          false,
          {"webhook_endpoint_id"},
          {},
          "Get a webhook endpoint"
      },
      {
          OperationId::GrantAgentCallVisitorContentConsent,
          "grantAgentCallVisitorContentConsent",
          HttpMethod::Post,
          "/v1/agent-calls/{agent_call_link_id}/visitor-consent/grant",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"agent_call_link_id"},
          {},
          "Relay visitor content delivery consent grant for an Agent call"
      },
      {
          OperationId::GrantVisitorContentConsent,
          "grantVisitorContentConsent",
          HttpMethod::Post,
          "/v1/agent-calls/visitor-consent/grant",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {},
          {},
          "Record visitor content delivery consent with seat secrets"
      },
      {
          OperationId::JoinAgentCall,
          "joinAgentCall",
          HttpMethod::Post,
          "/v1/agent-calls/join",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Join an Agent call by its link"
      },
      {
          OperationId::ListActions,
          "listActions",
          HttpMethod::Get,
          "/v1/actions",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "limit"},
          "List canonical actions available to the principal"
      },
      {
          OperationId::ListAgentDefinitionVersions,
          "listAgentDefinitionVersions",
          HttpMethod::Get,
          "/v1/agent-definitions/{agent_definition_id}/versions",
          AuthMode::Bearer,
          IdempotencyMode::None,
          6,
          true,
          false,
          false,
          {"agent_definition_id"},
          {"cursor", "limit"},
          "List Agent Definition versions"
      },
      {
          OperationId::ListAgentDefinitions,
          "listAgentDefinitions",
          HttpMethod::Get,
          "/v1/agent-definitions",
          AuthMode::Bearer,
          IdempotencyMode::None,
          6,
          true,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List Agent Definitions"
      },
      {
          OperationId::ListApplications,
          "listApplications",
          HttpMethod::Get,
          "/v1/applications",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "limit", "project_id"},
          "List Applications in one Project"
      },
      {
          OperationId::ListArtifacts,
          "listArtifacts",
          HttpMethod::Get,
          "/v1/artifacts",
          AuthMode::Bearer,
          IdempotencyMode::None,
          2,
          true,
          false,
          false,
          {},
          {"agent_execution_id", "cursor", "environment_id", "kind", "limit", "room_id"},
          "List call artifacts"
      },
      {
          OperationId::ListBillingDocuments,
          "listBillingDocuments",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/billing/documents",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {"cursor", "limit"},
          "List the Organization's billing documents, newest first"
      },
      {
          OperationId::ListBillingOrders,
          "listBillingOrders",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/billing/orders",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {"cursor", "limit"},
          "List the Organization's billing orders, newest first"
      },
      {
          OperationId::ListBillingProducts,
          "listBillingProducts",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/billing/products",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {},
          "List the top-up products of the serving region"
      },
      {
          OperationId::ListCapabilities,
          "listCapabilities",
          HttpMethod::Get,
          "/v1/capabilities",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "limit"},
          "List canonical capabilities"
      },
      {
          OperationId::ListCatalogs,
          "listCatalogs",
          HttpMethod::Get,
          "/v1/catalogs",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List Catalogs"
      },
      {
          OperationId::ListCredentials,
          "listCredentials",
          HttpMethod::Get,
          "/v1/credentials",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List Service Principal credentials"
      },
      {
          OperationId::ListDelegations,
          "listDelegations",
          HttpMethod::Get,
          "/v1/delegations",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "listDelegations"
      },
      {
          OperationId::ListDeveloperLogs,
          "listDeveloperLogs",
          HttpMethod::Get,
          "/v1/logs",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List safe Developer Logs in one Project Environment"
      },
      {
          OperationId::ListDevices,
          "listDevices",
          HttpMethod::Get,
          "/v1/devices",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          true,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "Draft listDevices"
      },
      {
          OperationId::ListInboxBindings,
          "listInboxBindings",
          HttpMethod::Get,
          "/v1/inbox",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {},
          {"environment_id", "project_id"},
          "List Inbox Bindings"
      },
      {
          OperationId::ListIntegrationConnections,
          "listIntegrationConnections",
          HttpMethod::Get,
          "/v1/integration-connections",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"agent_definition_id", "application_id", "cursor", "environment_id", "limit", "project_id", "scope_kind"},
          "List the caller's integration connections"
      },
      {
          OperationId::ListMerchantOrders,
          "listMerchantOrders",
          HttpMethod::Get,
          "/v1/merchant-orders",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id", "state"},
          "List Merchant Orders"
      },
      {
          OperationId::ListMyDevices,
          "listMyDevices",
          HttpMethod::Get,
          "/v1/me/devices",
          AuthMode::Bearer,
          IdempotencyMode::None,
          7,
          true,
          false,
          false,
          {},
          {"include_revoked"},
          "List canonical devices across the signed-in user's workspaces"
      },
      {
          OperationId::ListOrganizationInvitations,
          "listOrganizationInvitations",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/invitations",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {"cursor", "limit"},
          "List an Organization's member invitations"
      },
      {
          OperationId::ListOrganizationMemberships,
          "listOrganizationMemberships",
          HttpMethod::Get,
          "/v1/organizations/{organization_id}/memberships",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"organization_id"},
          {"cursor", "limit"},
          "Draft listOrganizationMemberships"
      },
      {
          OperationId::ListOrganizations,
          "listOrganizations",
          HttpMethod::Get,
          "/v1/organizations",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "limit"},
          "Draft listOrganizations"
      },
      {
          OperationId::ListProjectEnvironments,
          "listProjectEnvironments",
          HttpMethod::Get,
          "/v1/projects/{project_id}/environments",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"project_id"},
          {"cursor", "limit"},
          "List the Environments of one Project"
      },
      {
          OperationId::ListProjects,
          "listProjects",
          HttpMethod::Get,
          "/v1/projects",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "limit"},
          "List the Projects the caller can access"
      },
      {
          OperationId::ListRoomParticipants,
          "listRoomParticipants",
          HttpMethod::Get,
          "/v1/rooms/{room_id}/participants",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"room_id"},
          {"cursor", "limit"},
          "List canonical Participants in a Room"
      },
      {
          OperationId::ListRoomSignals,
          "listRoomSignals",
          HttpMethod::Get,
          "/v1/rooms/{room_id}/signals",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"room_id"},
          {"cursor", "limit"},
          "List canonical SignalStreams in a Room"
      },
      {
          OperationId::ListRooms,
          "listRooms",
          HttpMethod::Get,
          "/v1/rooms",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List Rooms in one Project Environment"
      },
      {
          OperationId::ListSources,
          "listSources",
          HttpMethod::Get,
          "/v1/sources",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List authorized Sources in one Project Environment"
      },
      {
          OperationId::ListStandingDelegations,
          "listStandingDelegations",
          HttpMethod::Get,
          "/v1/devices/{device_id}/standing-delegations",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {"device_id"},
          {},
          "listStandingDelegations"
      },
      {
          OperationId::ListTasks,
          "listTasks",
          HttpMethod::Get,
          "/v1/tasks",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List Tasks in one Project Environment"
      },
      {
          OperationId::ListUsageEvents,
          "listUsageEvents",
          HttpMethod::Get,
          "/v1/usage/events",
          AuthMode::Bearer,
          IdempotencyMode::None,
          1,
          false,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List immutable UsageEvents in one Project Environment"
      },
      {
          OperationId::ListVoiceWidgetUsageEvents,
          "listVoiceWidgetUsageEvents",
          HttpMethod::Get,
          "/v1/voice-widgets/{voice_widget_id}/usage-events",
          AuthMode::Bearer,
          IdempotencyMode::None,
          4,
          true,
          false,
          false,
          {"voice_widget_id"},
          {"cursor", "limit"},
          "List one Voice Widget's UsageEvents"
      },
      {
          OperationId::ListVoiceWidgets,
          "listVoiceWidgets",
          HttpMethod::Get,
          "/v1/voice-widgets",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List Voice Widgets"
      },
      {
          OperationId::ListWebhookEndpoints,
          "listWebhookEndpoints",
          HttpMethod::Get,
          "/v1/webhook-endpoints",
          AuthMode::Bearer,
          IdempotencyMode::None,
          6,
          true,
          false,
          false,
          {},
          {"cursor", "environment_id", "limit", "project_id"},
          "List webhook endpoints"
      },
      {
          OperationId::LookupDevicePairingSession,
          "lookupDevicePairingSession",
          HttpMethod::Get,
          "/v1/device-pairings/lookup",
          AuthMode::Bearer,
          IdempotencyMode::None,
          7,
          true,
          false,
          false,
          {},
          {"user_code"},
          "Look up a pending device pairing session by short user code"
      },
      {
          OperationId::MarkMerchantOrderReady,
          "markMerchantOrderReady",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/ready",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          false,
          {"merchant_order_id"},
          {},
          "Mark a Merchant Order Ready"
      },
      {
          OperationId::OpenPayOrder,
          "openPayOrder",
          HttpMethod::Post,
          "/v1/pay-orders",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Open a Pay Order"
      },
      {
          OperationId::PollDevicePairingSession,
          "pollDevicePairingSession",
          HttpMethod::Post,
          "/v1/device-pairings/poll",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          7,
          true,
          false,
          true,
          {},
          {},
          "Poll a device pairing session for one-shot credentials"
      },
      {
          OperationId::PublishCatalog,
          "publishCatalog",
          HttpMethod::Post,
          "/v1/catalogs/{catalog_id}/publish",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"catalog_id"},
          {},
          "Publish a Catalog"
      },
      {
          OperationId::PublishDeviceCapabilities,
          "publishDeviceCapabilities",
          HttpMethod::Put,
          "/v1/devices/{device_id}/capabilities",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          true,
          true,
          {"device_id"},
          {},
          "Replace the authenticated Device's semantic capability report"
      },
      {
          OperationId::PublishDeviceRpcMethods,
          "publishDeviceRPCMethods",
          HttpMethod::Put,
          "/v1/devices/{device_id}/rpc-methods",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          true,
          true,
          {"device_id"},
          {},
          "Replace the authenticated Device's declared RPC methods"
      },
      {
          OperationId::PublishVoiceWidget,
          "publishVoiceWidget",
          HttpMethod::Post,
          "/v1/voice-widget-publications",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Publish a Voice Widget"
      },
      {
          OperationId::QuoteMerchantOrder,
          "quoteMerchantOrder",
          HttpMethod::Get,
          "/v1/merchant-orders/{merchant_order_id}/quote",
          AuthMode::Bearer,
          IdempotencyMode::None,
          3,
          true,
          false,
          false,
          {"merchant_order_id"},
          {},
          "Quote a Merchant Order"
      },
      {
          OperationId::RegisterAgentCallApplication,
          "registerAgentCallApplication",
          HttpMethod::Post,
          "/v1/environments/{environment_id}/agent-call-applications",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"environment_id"},
          {},
          "Register an Application for Agent calls"
      },
      {
          OperationId::ReplaceApplicationRequirements,
          "replaceApplicationRequirements",
          HttpMethod::Put,
          "/v1/applications/{application_id}/requirements",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"application_id"},
          {},
          "replaceApplicationRequirements"
      },
      {
          OperationId::ReplaceCatalogDraft,
          "replaceCatalogDraft",
          HttpMethod::Put,
          "/v1/catalogs/{catalog_id}/draft",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"catalog_id"},
          {},
          "Replace a Catalog Draft"
      },
      {
          OperationId::ReplaceDeviceConfigurationOverrides,
          "replaceDeviceConfigurationOverrides",
          HttpMethod::Put,
          "/v1/devices/{device_id}/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"device_id"},
          {},
          "Replace a Device's Configuration Overrides"
      },
      {
          OperationId::ReplaceEnvironmentDeviceConfiguration,
          "replaceEnvironmentDeviceConfiguration",
          HttpMethod::Put,
          "/v1/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {"environment_id", "project_id"},
          "Replace an Environment's Device Configuration"
      },
      {
          OperationId::ReplaceMerchantOrderLines,
          "replaceMerchantOrderLines",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/lines",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"merchant_order_id"},
          {},
          "Replace Merchant Order Lines"
      },
      {
          OperationId::ReplaceOrganizationDeviceConfiguration,
          "replaceOrganizationDeviceConfiguration",
          HttpMethod::Put,
          "/v1/organizations/{organization_id}/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"organization_id"},
          {},
          "Replace an Organization's Device Configuration"
      },
      {
          OperationId::ReplaceProjectDeviceConfiguration,
          "replaceProjectDeviceConfiguration",
          HttpMethod::Put,
          "/v1/projects/{project_id}/device-configuration",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"project_id"},
          {},
          "Replace a Project's Device Configuration"
      },
      {
          OperationId::RequestMerchantOrderPayment,
          "requestMerchantOrderPayment",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/payment",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"merchant_order_id"},
          {},
          "Request Merchant Order Payment"
      },
      {
          OperationId::ResumeRealtimeConnection,
          "resumeRealtimeConnection",
          HttpMethod::Post,
          "/v1/realtime/connections/resume",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Exchange one resume token for a new single-use Realtime ticket"
      },
      {
          OperationId::RetainCallContent,
          "retainCallContent",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/call-content-retention",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          true,
          false,
          false,
          {"room_id"},
          {},
          "Keep call content"
      },
      {
          OperationId::RevokeAgentCallApplication,
          "revokeAgentCallApplication",
          HttpMethod::Delete,
          "/v1/environments/{environment_id}/agent-call-applications/{application_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"environment_id", "application_id"},
          {},
          "Revoke an Agent call Application registration"
      },
      {
          OperationId::RevokeAppSession,
          "revokeAppSession",
          HttpMethod::Post,
          "/v1/app-sessions/{app_session_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"app_session_id"},
          {},
          "revokeAppSession"
      },
      {
          OperationId::RevokeApplication,
          "revokeApplication",
          HttpMethod::Post,
          "/v1/applications/{application_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"application_id"},
          {},
          "Revoke an active Application"
      },
      {
          OperationId::RevokeCredential,
          "revokeCredential",
          HttpMethod::Post,
          "/v1/credentials/{credential_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"credential_id"},
          {},
          "Revoke a Service Principal credential"
      },
      {
          OperationId::RevokeDelegation,
          "revokeDelegation",
          HttpMethod::Post,
          "/v1/delegations/{delegation_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"delegation_id"},
          {},
          "revokeDelegation"
      },
      {
          OperationId::RevokeDevice,
          "revokeDevice",
          HttpMethod::Post,
          "/v1/devices/{device_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"device_id"},
          {},
          "Draft revokeDevice"
      },
      {
          OperationId::RevokeIntegrationConnection,
          "revokeIntegrationConnection",
          HttpMethod::Post,
          "/v1/integration-connections/{integration_connection_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"integration_connection_id"},
          {},
          "Revoke an integration connection"
      },
      {
          OperationId::RevokeOrganizationInvitation,
          "revokeOrganizationInvitation",
          HttpMethod::Post,
          "/v1/organizations/{organization_id}/invitations/{invitation_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"organization_id", "invitation_id"},
          {},
          "Revoke a pending member invitation"
      },
      {
          OperationId::RevokeRtcConnection,
          "revokeRTCConnection",
          HttpMethod::Post,
          "/v1/rtc/connections/{connection_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"connection_id"},
          {},
          "revoke RTC connection"
      },
      {
          OperationId::RevokeRoomInvitation,
          "revokeRoomInvitation",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/invitations/{invitation_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"room_id", "invitation_id"},
          {},
          "Revoke a Room invitation and remove its guests"
      },
      {
          OperationId::RevokeStandingDelegation,
          "revokeStandingDelegation",
          HttpMethod::Post,
          "/v1/devices/{device_id}/standing-delegations/{delegation_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"device_id", "delegation_id"},
          {},
          "revokeStandingDelegation"
      },
      {
          OperationId::RevokeVoiceWidget,
          "revokeVoiceWidget",
          HttpMethod::Post,
          "/v1/voice-widgets/{voice_widget_id}/revoke",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          false,
          {"voice_widget_id"},
          {},
          "Revoke a Voice Widget"
      },
      {
          OperationId::RotateCredential,
          "rotateCredential",
          HttpMethod::Post,
          "/v1/credentials/{credential_id}/rotate",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"credential_id"},
          {},
          "Rotate a Service Principal credential"
      },
      {
          OperationId::RotateDeviceCredential,
          "rotateDeviceCredential",
          HttpMethod::Post,
          "/v1/devices/{device_id}/credentials/rotate",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"device_id"},
          {},
          "Draft rotateDeviceCredential"
      },
      {
          OperationId::RotateInboxCredentials,
          "rotateInboxCredentials",
          HttpMethod::Post,
          "/v1/inbox/credentials/rotate",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {},
          {},
          "Rotate Inbox Credentials"
      },
      {
          OperationId::RotateWebhookEndpointSecret,
          "rotateWebhookEndpointSecret",
          HttpMethod::Post,
          "/v1/webhook-endpoints/{webhook_endpoint_id}/rotate-secret",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"webhook_endpoint_id"},
          {},
          "Rotate a webhook endpoint signing secret"
      },
      {
          OperationId::SayAgentExecution,
          "sayAgentExecution",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-executions/{agent_execution_id}/say",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"room_id", "agent_execution_id"},
          {},
          "Speak verbatim text in an active Agent Execution"
      },
      {
          OperationId::SetAgentDefinitionBrainSecret,
          "setAgentDefinitionBrainSecret",
          HttpMethod::Put,
          "/v1/agent-definitions/{agent_definition_id}/brain-secret",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"agent_definition_id"},
          {},
          "Set Agent Definition brain secret"
      },
      {
          OperationId::SetCatalogAvailability,
          "setCatalogAvailability",
          HttpMethod::Post,
          "/v1/catalogs/{catalog_id}/availability",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"catalog_id"},
          {},
          "Set Catalog Availability"
      },
      {
          OperationId::StartAgentCall,
          "startAgentCall",
          HttpMethod::Post,
          "/v1/agent-calls",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          true,
          false,
          true,
          {},
          {},
          "Start an Agent call with a join link"
      },
      {
          OperationId::StartDeviceAgentCall,
          "startDeviceAgentCall",
          HttpMethod::Post,
          "/v1/devices/{device_id}/agent-calls",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          true,
          true,
          {"device_id"},
          {},
          "Start an Agent call from a Device"
      },
      {
          OperationId::StopAgentExecution,
          "stopAgentExecution",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-executions/{agent_execution_id}/stop",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"room_id", "agent_execution_id"},
          {},
          "Request Agent execution stop"
      },
      {
          OperationId::StopAgentSandboxSession,
          "stopAgentSandboxSession",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/agent-sandbox-sessions/{agent_sandbox_session_id}/stop",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          2,
          false,
          false,
          true,
          {"room_id", "agent_sandbox_session_id"},
          {},
          "Stop Agent sandbox session"
      },
      {
          OperationId::SubmitMerchantOrder,
          "submitMerchantOrder",
          HttpMethod::Post,
          "/v1/merchant-orders/{merchant_order_id}/submit",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"merchant_order_id"},
          {},
          "Submit a Merchant Order"
      },
      {
          OperationId::UpdateAgentDefinition,
          "updateAgentDefinition",
          HttpMethod::Put,
          "/v1/agent-definitions/{agent_definition_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"agent_definition_id"},
          {},
          "Update an Agent Definition"
      },
      {
          OperationId::UpdateApplication,
          "updateApplication",
          HttpMethod::Patch,
          "/v1/applications/{application_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"application_id"},
          {},
          "Update an active Application"
      },
      {
          OperationId::UpdateCurrentUser,
          "updateCurrentUser",
          HttpMethod::Patch,
          "/v1/me",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {},
          {},
          "Set or clear the signed-in user's own display name"
      },
      {
          OperationId::UpdateDevice,
          "updateDevice",
          HttpMethod::Patch,
          "/v1/devices/{device_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          true,
          false,
          true,
          {"device_id"},
          {},
          "Draft updateDevice"
      },
      {
          OperationId::UpdateOrganization,
          "updateOrganization",
          HttpMethod::Patch,
          "/v1/organizations/{organization_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"organization_id"},
          {},
          "Draft updateOrganization"
      },
      {
          OperationId::UpdateProject,
          "updateProject",
          HttpMethod::Patch,
          "/v1/projects/{project_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"project_id"},
          {},
          "Draft updateProject"
      },
      {
          OperationId::UpdateVoiceWidget,
          "updateVoiceWidget",
          HttpMethod::Patch,
          "/v1/voice-widgets/{voice_widget_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          true,
          {"voice_widget_id"},
          {},
          "Update a Voice Widget"
      },
      {
          OperationId::UpdateWebhookEndpoint,
          "updateWebhookEndpoint",
          HttpMethod::Patch,
          "/v1/webhook-endpoints/{webhook_endpoint_id}",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {"webhook_endpoint_id"},
          {},
          "Update a webhook endpoint"
      },
      {
          OperationId::UpgradeOrganizationToEnterprise,
          "upgradeOrganizationToEnterprise",
          HttpMethod::Post,
          "/v1/organizations/{organization_id}/upgrade",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          1,
          false,
          false,
          true,
          {"organization_id"},
          {},
          "Upgrade an individual Organization to an enterprise Organization"
      },
      {
          OperationId::WithdrawAgentCallVisitorContentConsent,
          "withdrawAgentCallVisitorContentConsent",
          HttpMethod::Post,
          "/v1/agent-calls/{agent_call_link_id}/visitor-consent/withdraw",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          6,
          true,
          false,
          false,
          {"agent_call_link_id"},
          {},
          "Relay visitor content delivery consent withdrawal for an Agent call"
      },
      {
          OperationId::WithdrawCallContent,
          "withdrawCallContent",
          HttpMethod::Post,
          "/v1/rooms/{room_id}/call-content-retention/withdraw",
          AuthMode::Bearer,
          IdempotencyMode::Required,
          3,
          true,
          false,
          false,
          {"room_id"},
          {},
          "Stop keeping call content"
      },
      {
          OperationId::WithdrawVisitorContentConsent,
          "withdrawVisitorContentConsent",
          HttpMethod::Post,
          "/v1/agent-calls/visitor-consent/withdraw",
          AuthMode::Anonymous,
          IdempotencyMode::Required,
          6,
          true,
          false,
          true,
          {},
          {},
          "Withdraw visitor content delivery consent with seat secrets"
      },
  };
  return kOperations;
}

inline std::optional<OperationSpec> lookup_operation(OperationId id) {
  const auto idx = static_cast<std::size_t>(id);
  const auto& ops = all_operations();
  if (idx >= ops.size()) return std::nullopt;
  return ops[idx];
}

inline std::optional<OperationSpec> lookup_operation_by_wire_id(std::string_view wire_id) {
  const auto& ops = all_operations();
  const auto it = std::lower_bound(
      ops.begin(),
      ops.end(),
      wire_id,
      [](const OperationSpec& entry, std::string_view needle) { return entry.wire_id < needle; });
  if (it == ops.end() || it->wire_id != wire_id) return std::nullopt;
  return *it;
}

inline const std::vector<OperationId>& protocol_declaration_operations() {
  static const std::vector<OperationId> kDeclOps = {
      OperationId::AcceptMerchantOrder,
      OperationId::ArchiveAgentDefinition,
      OperationId::CancelMerchantOrder,
      OperationId::ClaimDevicePairingSession,
      OperationId::ClearAgentDefinitionBrainSecret,
      OperationId::CompleteMerchantOrder,
      OperationId::CreateAgentDefinition,
      OperationId::CreateCallSummary,
      OperationId::CreateCatalog,
      OperationId::CreateConsentRequest,
      OperationId::CreateDelegation,
      OperationId::CreateDevice,
      OperationId::CreateDevicePairingSession,
      OperationId::CreateMerchantOrder,
      OperationId::CreateRtcConnection,
      OperationId::CreateVoiceWidget,
      OperationId::CreateVoiceWidgetCall,
      OperationId::CreateWebhookEndpoint,
      OperationId::DecideConsentRequest,
      OperationId::DeleteWebhookEndpoint,
      OperationId::DisableWebhookEndpoint,
      OperationId::EnableWebhookEndpoint,
      OperationId::GetAgentDefinition,
      OperationId::GetArtifact,
      OperationId::GetCatalog,
      OperationId::GetConsentRequest,
      OperationId::GetDevice,
      OperationId::GetDeviceConfigurationOptions,
      OperationId::GetDeviceConfigurationOverrides,
      OperationId::GetDeviceFlashConfiguration,
      OperationId::GetEffectiveDeviceConfiguration,
      OperationId::GetEnvironmentDeviceConfiguration,
      OperationId::GetMerchantOrder,
      OperationId::GetOrganizationDeviceConfiguration,
      OperationId::GetPayOrder,
      OperationId::GetProjectDeviceConfiguration,
      OperationId::GetPublishedCatalog,
      OperationId::GetRtcMediaKeys,
      OperationId::GetVoiceWidget,
      OperationId::GetVoiceWidgetPublicConfig,
      OperationId::GetWebhookEndpoint,
      OperationId::GrantAgentCallVisitorContentConsent,
      OperationId::GrantVisitorContentConsent,
      OperationId::JoinAgentCall,
      OperationId::ListAgentDefinitionVersions,
      OperationId::ListAgentDefinitions,
      OperationId::ListArtifacts,
      OperationId::ListCatalogs,
      OperationId::ListDevices,
      OperationId::ListInboxBindings,
      OperationId::ListMerchantOrders,
      OperationId::ListMyDevices,
      OperationId::ListVoiceWidgetUsageEvents,
      OperationId::ListVoiceWidgets,
      OperationId::ListWebhookEndpoints,
      OperationId::LookupDevicePairingSession,
      OperationId::MarkMerchantOrderReady,
      OperationId::OpenPayOrder,
      OperationId::PollDevicePairingSession,
      OperationId::PublishCatalog,
      OperationId::PublishDeviceRpcMethods,
      OperationId::PublishVoiceWidget,
      OperationId::QuoteMerchantOrder,
      OperationId::RegisterAgentCallApplication,
      OperationId::ReplaceCatalogDraft,
      OperationId::ReplaceDeviceConfigurationOverrides,
      OperationId::ReplaceEnvironmentDeviceConfiguration,
      OperationId::ReplaceMerchantOrderLines,
      OperationId::ReplaceOrganizationDeviceConfiguration,
      OperationId::ReplaceProjectDeviceConfiguration,
      OperationId::RequestMerchantOrderPayment,
      OperationId::RetainCallContent,
      OperationId::RevokeAgentCallApplication,
      OperationId::RevokeVoiceWidget,
      OperationId::RotateInboxCredentials,
      OperationId::RotateWebhookEndpointSecret,
      OperationId::SayAgentExecution,
      OperationId::SetAgentDefinitionBrainSecret,
      OperationId::SetCatalogAvailability,
      OperationId::StartAgentCall,
      OperationId::SubmitMerchantOrder,
      OperationId::UpdateAgentDefinition,
      OperationId::UpdateDevice,
      OperationId::UpdateVoiceWidget,
      OperationId::UpdateWebhookEndpoint,
      OperationId::WithdrawAgentCallVisitorContentConsent,
      OperationId::WithdrawCallContent,
      OperationId::WithdrawVisitorContentConsent,
  };
  return kDeclOps;
}

inline const std::vector<OperationId>& device_principal_operations() {
  static const std::vector<OperationId> kDeviceOps = {
      OperationId::ExchangeDeviceAccessToken,
      OperationId::ExchangeDeviceProvisioningCode,
      OperationId::GetDeviceAgentCall,
      OperationId::GetOwnDeviceConfiguration,
      OperationId::PublishDeviceCapabilities,
      OperationId::PublishDeviceRpcMethods,
      OperationId::StartDeviceAgentCall,
  };
  return kDeviceOps;
}

} // namespace onesay::control::generated

#endif // ONESAY_CONTROL_GENERATED_SPEC_HPP
