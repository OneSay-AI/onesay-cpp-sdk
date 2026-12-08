#include "onesay/control/errors.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>

#include "onesay/control/json.hpp"

namespace onesay::control {

namespace {

bool is_ascii_ws(unsigned char c) noexcept {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

bool is_utf8_ws_at(std::string_view s, std::size_t pos, std::size_t& bytes_out) noexcept {
  const auto b0 = static_cast<unsigned char>(s[pos]);
  if (is_ascii_ws(b0)) {
    bytes_out = 1u;
    return true;
  }
  // U+00A0 (0xc2 0xa0) NBSP, U+0085 (0xc2 0x85) NEL
  if (pos + 1u < s.size() && b0 == 0xc2u) {
    const auto b1 = static_cast<unsigned char>(s[pos + 1u]);
    if (b1 == 0xa0u || b1 == 0x85u) {
      bytes_out = 2u;
      return true;
    }
  }
  // U+1680, U+2000..U+200A, U+2028, U+2029, U+202F, U+205F, U+3000
  if (pos + 2u < s.size()) {
    const auto b1 = static_cast<unsigned char>(s[pos + 1u]);
    const auto b2 = static_cast<unsigned char>(s[pos + 2u]);
    if (b0 == 0xe1u && b1 == 0x9au && b2 == 0x80u) {
      bytes_out = 3u;
      return true;
    }
    if (b0 == 0xe2u && b1 == 0x80u && ((b2 >= 0x80u && b2 <= 0x8au) || b2 == 0xa8u || b2 == 0xa9u || b2 == 0xafu)) {
      bytes_out = 3u;
      return true;
    }
    if (b0 == 0xe2u && b1 == 0x81u && b2 == 0x9fu) {
      bytes_out = 3u;
      return true;
    }
    if (b0 == 0xe3u && b1 == 0x80u && b2 == 0x80u) {
      bytes_out = 3u;
      return true;
    }
  }
  bytes_out = 0u;
  return false;
}

bool starts_with_icase(std::string_view value, std::string_view prefix) noexcept {
  if (value.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    char a = value[i];
    char b = prefix[i];
    if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
    if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
    if (a != b) return false;
  }
  return true;
}

bool parse_int_fixed(std::string_view s, int& out) noexcept {
  if (s.empty()) return false;
  int val = 0;
  for (char ch : s) {
    if (ch < '0' || ch > '9') return false;
    val = val * 10 + (ch - '0');
  }
  out = val;
  return true;
}

std::int64_t days_from_civil(int year, unsigned month, unsigned day) noexcept {
  year -= month <= 2u ? 1 : 0;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy = (153u * (month + (month > 2u ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + day - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return static_cast<std::int64_t>(era) * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

// Parses IMF-fixdate: "Sun, 06 Nov 1994 08:49:37 GMT"
std::optional<std::int64_t> parse_http_imf_date(std::string_view raw) noexcept {
  if (raw.size() != 29u) return std::nullopt;
  if (raw[3] != ',' || raw[4] != ' ' || raw[7] != ' ' || raw[11] != ' '
      || raw[16] != ' ' || raw[19] != ':' || raw[22] != ':' || raw[25] != ' ') {
    return std::nullopt;
  }
  if (raw.substr(26) != "GMT") return std::nullopt;

  int day = 0;
  int year = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  if (!parse_int_fixed(raw.substr(5, 2), day)
      || !parse_int_fixed(raw.substr(12, 4), year)
      || !parse_int_fixed(raw.substr(17, 2), hour)
      || !parse_int_fixed(raw.substr(20, 2), minute)
      || !parse_int_fixed(raw.substr(23, 2), second)) {
    return std::nullopt;
  }
  static constexpr std::string_view kMonths[12] = {
      "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
  };
  const std::string_view mon_str = raw.substr(8, 3);
  unsigned month = 0u;
  for (unsigned i = 0u; i < 12u; ++i) {
    if (kMonths[i] == mon_str) {
      month = i + 1u;
      break;
    }
  }
  if (month == 0u || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) {
    return std::nullopt;
  }
  const std::int64_t days = days_from_civil(year, month, static_cast<unsigned>(day));
  return days * 86400LL + static_cast<std::int64_t>(hour) * 3600LL
       + static_cast<std::int64_t>(minute) * 60LL + static_cast<std::int64_t>(second);
}

} // namespace

bool has_ascii_control(std::string_view value) noexcept {
  for (char ch : value) {
    const auto uc = static_cast<unsigned char>(ch);
    if (uc < 0x20u || uc == 0x7fu) {
      return true;
    }
  }
  return false;
}

bool has_any_whitespace(std::string_view value) noexcept {
  std::size_t pos = 0u;
  while (pos < value.size()) {
    std::size_t ws_bytes = 0u;
    if (is_utf8_ws_at(value, pos, ws_bytes)) {
      return true;
    }
    ++pos;
  }
  return false;
}

std::string_view trim_whitespace(std::string_view value) noexcept {
  std::size_t start = 0u;
  while (start < value.size()) {
    std::size_t ws_bytes = 0u;
    if (!is_utf8_ws_at(value, start, ws_bytes)) {
      break;
    }
    start += ws_bytes;
  }
  std::size_t end = value.size();
  while (end > start) {
    if (is_ascii_ws(static_cast<unsigned char>(value[end - 1u]))) {
      --end;
      continue;
    }
    bool stripped = false;
    if (end >= start + 2u) {
      std::size_t ws_bytes = 0u;
      if (is_utf8_ws_at(value, end - 2u, ws_bytes) && ws_bytes == 2u) {
        end -= 2u;
        stripped = true;
      }
    }
    if (!stripped && end >= start + 3u) {
      std::size_t ws_bytes = 0u;
      if (is_utf8_ws_at(value, end - 3u, ws_bytes) && ws_bytes == 3u) {
        end -= 3u;
        stripped = true;
      }
    }
    if (!stripped) break;
  }
  return value.substr(start, end - start);
}

std::string OneSayError::format_what(
    const std::string& raw_code,
    const std::string& message,
    int status,
    const std::string& request_id,
    std::optional<int> retry_after_ms) {
  std::ostringstream out;
  out << "onesay: " << (raw_code.empty() ? "message_invalid" : raw_code) << ": " << message;
  if (status > 0) {
    out << " (status=" << status << ")";
  }
  if (!request_id.empty()) {
    out << " (request_id=" << request_id << ")";
  }
  if (retry_after_ms.has_value()) {
    out << " (retry_after_ms=" << *retry_after_ms << ")";
  }
  return out.str();
}

OneSayError::OneSayError(
    std::optional<generated::ErrorCode> code,
    std::string raw_code,
    int status,
    std::string type,
    std::string message,
    std::string request_id,
    std::optional<int> retry_after_ms,
    std::optional<generated::JsonObject> details,
    bool retryable)
    : std::runtime_error(format_what(raw_code, message, status, request_id, retry_after_ms)),
      code_(code),
      raw_code_(std::move(raw_code)),
      status_(status),
      type_(std::move(type)),
      message_(std::move(message)),
      request_id_(std::move(request_id)),
      retry_after_ms_(retry_after_ms),
      details_(std::move(details)),
      retryable_(retryable) {}

OneSayError OneSayError::invalid_input(std::string message, generated::ErrorCode code) {
  const auto meta = generated::lookup_error_code(code);
  const std::string wire = meta.has_value() ? std::string(meta->wire_code) : "message_invalid";
  return OneSayError(code, wire, 0, "sdk.invalid_input", std::move(message), {}, std::nullopt, std::nullopt, false);
}

OneSayError OneSayError::response_invalid(
    std::string message, int status, std::string request_id, std::string type) {
  return OneSayError(
      generated::ErrorCode::MessageInvalid,
      "message_invalid",
      status,
      std::move(type),
      std::move(message),
      std::string(trim_whitespace(request_id)),
      std::nullopt,
      std::nullopt,
      false);
}

OneSayError OneSayError::forbidden_server_credential() {
  return OneSayError(
      generated::ErrorCode::TokenInvalid,
      "token_invalid",
      0,
      "sdk.forbidden_server_credential",
      "server API keys (osp_*) are forbidden in public client applications; supply a short-lived bearer token or use ServerClient on trusted backends",
      {},
      std::nullopt,
      std::nullopt,
      false);
}

OneSayError OneSayError::network(std::string message, bool retryable) {
  return OneSayError(
      generated::ErrorCode::ClientNetworkUnavailable,
      "client_network_unavailable",
      0,
      "sdk.network",
      std::move(message),
      {},
      std::nullopt,
      std::nullopt,
      retryable);
}

OneSayError OneSayError::response_too_large(std::size_t limit_bytes, int status, std::string request_id) {
  return OneSayError(
      generated::ErrorCode::MessageInvalid,
      "message_invalid",
      status,
      "sdk.response_too_large",
      "response body exceeded the configured " + std::to_string(limit_bytes) + "-byte limit",
      std::string(trim_whitespace(request_id)),
      std::nullopt,
      std::nullopt,
      false);
}

OneSayError OneSayError::redirect_refused(int status, std::string request_id) {
  return OneSayError(
      generated::ErrorCode::MessageInvalid,
      "message_invalid",
      status,
      "sdk.redirect_refused",
      "OneSay Control API client refused HTTP " + std::to_string(status) + " redirect",
      std::string(trim_whitespace(request_id)),
      std::nullopt,
      std::nullopt,
      false);
}

OneSayError OneSayError::cancelled(std::string message) {
  return OneSayError(
      generated::ErrorCode::ClientNetworkUnavailable,
      "client_network_unavailable",
      0,
      "sdk.request_cancelled",
      std::move(message),
      {},
      std::nullopt,
      std::nullopt,
      false);
}

bool is_forbidden_server_api_key(std::string_view raw) noexcept {
  std::string_view s = trim_whitespace(raw);
  while (s.size() > 6u && starts_with_icase(s, "bearer")) {
    std::string_view rest = s.substr(6u);
    std::size_t ws_bytes = 0u;
    if (rest.empty() || !is_utf8_ws_at(rest, 0u, ws_bytes)) {
      break;
    }
    s = trim_whitespace(rest);
  }
  if (starts_with_icase(s, "osp_")) {
    return true;
  }
  try {
    for (std::string_view prefix : generated::forbidden_client_credential_prefixes()) {
      if (!prefix.empty() && starts_with_icase(s, prefix)) {
        return true;
      }
    }
  } catch (...) {
    // Fail closed if static prefix table initialization encounters an allocation failure.
    return true;
  }
  return false;
}

std::string validate_client_bearer_token(std::string_view raw) {
  const std::string_view trimmed = trim_whitespace(raw);
  if (trimmed.empty()) {
    throw OneSayError(
        generated::ErrorCode::AuthenticationRequired,
        "authentication_required",
        0,
        "sdk.auth_missing",
        "bearer token provider returned an empty credential",
        {},
        std::nullopt,
        std::nullopt,
        false);
  }
  if (has_ascii_control(trimmed)) {
    throw OneSayError::invalid_input(
        "bearer token contains invalid control characters",
        generated::ErrorCode::TokenInvalid);
  }
  if (is_forbidden_server_api_key(trimmed)) {
    throw OneSayError::forbidden_server_credential();
  }
  if (has_any_whitespace(trimmed)) {
    throw OneSayError::invalid_input(
        "bearer token must not contain whitespace",
        generated::ErrorCode::TokenInvalid);
  }
  return std::string(trimmed);
}

std::string validate_server_credential(std::string_view raw) {
  const std::string_view trimmed = trim_whitespace(raw);
  if (trimmed.empty()) {
    throw OneSayError(
        generated::ErrorCode::AuthenticationRequired,
        "authentication_required",
        0,
        "sdk.auth_missing",
        "server credential provider returned an empty credential",
        {},
        std::nullopt,
        std::nullopt,
        false);
  }
  if (has_ascii_control(trimmed)) {
    throw OneSayError::invalid_input(
        "server credential contains invalid control characters",
        generated::ErrorCode::TokenInvalid);
  }
  if (has_any_whitespace(trimmed)) {
    throw OneSayError::invalid_input(
        "server credential must not contain whitespace",
        generated::ErrorCode::TokenInvalid);
  }
  return std::string(trimmed);
}

OneSayError decode_api_error(
    std::string_view body,
    int status,
    std::string_view header_request_id,
    std::optional<int> retry_after_ms) {
  const std::string req_id(trim_whitespace(header_request_id));
  if (!body.empty()) {
    try {
      const auto parsed = parse_json(body);
      const auto env = error_envelope_from_json(parsed);
      if (!env.error.code.empty() && !env.error.message.empty()) {
        std::string resolved_req_id(trim_whitespace(env.error.request_id));
        if (resolved_req_id.empty()) {
          resolved_req_id = req_id;
        }
        std::optional<int> resolved_retry = retry_after_ms;
        if (!resolved_retry.has_value() && env.error.details.has_value()) {
          const auto it = env.error.details->find("retry_after_ms");
          if (it != env.error.details->end()) {
            if (const auto* iv = std::get_if<std::int64_t>(&it->second.value)) {
              if (*iv >= 0 && *iv <= std::numeric_limits<int>::max()) {
                resolved_retry = static_cast<int>(*iv);
              }
            } else if (const auto* dv = std::get_if<double>(&it->second.value)) {
              if (std::isfinite(*dv) && *dv >= 0.0
                  && *dv <= static_cast<double>(std::numeric_limits<int>::max())) {
                resolved_retry = static_cast<int>(std::llround(*dv));
              }
            }
          }
        }
        std::optional<generated::ErrorCode> known_code = std::nullopt;
        if (const auto meta = generated::lookup_error_code_by_wire_code(env.error.code); meta.has_value()) {
          known_code = meta->code;
        }
        const std::string err_type = env.error.type.empty() ? "api_error" : env.error.type;
        return OneSayError(
            known_code,
            env.error.code,
            status,
            err_type,
            env.error.message,
            resolved_req_id,
            resolved_retry,
            env.error.details,
            env.error.retryable);
      }
    } catch (...) {
      // Fall back to HTTP status classification below.
    }
  }

  if (status == 429) {
    return OneSayError(
        generated::ErrorCode::RateLimited,
        "rate_limited",
        status,
        "sdk.http_rate_limited",
        "OneSay API returned HTTP 429 rate limited",
        req_id,
        retry_after_ms,
        std::nullopt,
        true);
  }
  if (status >= 500) {
    return OneSayError(
        generated::ErrorCode::ServiceUnavailable,
        "service_unavailable",
        status,
        "sdk.http_transient",
        "OneSay API returned transient HTTP " + std::to_string(status),
        req_id,
        retry_after_ms,
        std::nullopt,
        true);
  }
  return OneSayError(
      generated::ErrorCode::MessageInvalid,
      "message_invalid",
      status,
      "sdk.response_invalid",
      "OneSay API error response is not a canonical error envelope",
      req_id,
      retry_after_ms,
      std::nullopt,
      false);
}

std::optional<int> parse_retry_after_ms(std::string_view header_value, std::int64_t now_unix_secs) {
  const std::string_view trimmed = trim_whitespace(header_value);
  if (trimmed.empty()) {
    return std::nullopt;
  }

  // Try numeric delta-seconds first (locale-independent).
  bool looks_numeric = true;
  bool seen_dot = false;
  for (std::size_t i = 0; i < trimmed.size(); ++i) {
    const char ch = trimmed[i];
    if (ch >= '0' && ch <= '9') continue;
    if (ch == '.' && !seen_dot && i > 0u && i + 1u < trimmed.size()) {
      seen_dot = true;
      continue;
    }
    looks_numeric = false;
    break;
  }
  if (looks_numeric) {
    std::istringstream iss{std::string(trimmed)};
    iss.imbue(std::locale::classic());
    double seconds = 0.0;
    if ((iss >> seconds) && iss.eof() && std::isfinite(seconds) && seconds >= 0.0) {
      if (seconds > 86400.0) seconds = 86400.0;
      return static_cast<int>(std::llround(seconds * 1000.0));
    }
  }

  if (const auto target_secs = parse_http_imf_date(trimmed); target_secs.has_value()) {
    std::int64_t delta = *target_secs - now_unix_secs;
    if (delta < 0) delta = 0;
    if (delta > 86400) delta = 86400;
    return static_cast<int>(delta * 1000LL);
  }

  return std::nullopt;
}

} // namespace onesay::control
