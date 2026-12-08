#include "onesay/control/pairing.hpp"

#include <cstdint>
#include <utility>

#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_spec.hpp"
#include "onesay/control/json.hpp"

namespace onesay::control {

namespace {

inline constexpr std::string_view kCrockfordAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

bool is_pairing_separator_codepoint(std::uint32_t cp) noexcept {
  switch (cp) {
    case ' ':
    case '\t':
    case '\r':
    case '\n':
    case '-':
    case '_':
    case 0x00b7u: // middle dot
    case 0x2022u: // bullet
    case 0x2027u: // hyphenation point
    case 0x2219u: // mathematical bullet
    case 0x2013u: // en dash
    case 0x2014u: // em dash
    case 0xff0du: // fullwidth hyphen-minus
      return true;
    default:
      return false;
  }
}

bool decode_next_utf8(std::string_view s, std::size_t& pos, std::uint32_t& cp) noexcept {
  if (pos >= s.size()) return false;
  const auto b0 = static_cast<unsigned char>(s[pos]);
  if (b0 < 0x80u) {
    cp = b0;
    ++pos;
    return true;
  }
  if ((b0 & 0xe0u) == 0xc0u && pos + 1u < s.size()) {
    const auto b1 = static_cast<unsigned char>(s[pos + 1u]);
    if ((b1 & 0xc0u) != 0x80u) return false;
    cp = ((static_cast<std::uint32_t>(b0 & 0x1fu)) << 6) | (b1 & 0x3fu);
    if (cp < 0x80u) return false;
    pos += 2u;
    return true;
  }
  if ((b0 & 0xf0u) == 0xe0u && pos + 2u < s.size()) {
    const auto b1 = static_cast<unsigned char>(s[pos + 1u]);
    const auto b2 = static_cast<unsigned char>(s[pos + 2u]);
    if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u) return false;
    cp = ((static_cast<std::uint32_t>(b0 & 0x0fu)) << 12)
       | ((static_cast<std::uint32_t>(b1 & 0x3fu)) << 6)
       | (b2 & 0x3fu);
    if (cp < 0x800u || (cp >= 0xd800u && cp <= 0xdfffu)) return false;
    pos += 3u;
    return true;
  }
  if ((b0 & 0xf8u) == 0xf0u && pos + 3u < s.size()) {
    const auto b1 = static_cast<unsigned char>(s[pos + 1u]);
    const auto b2 = static_cast<unsigned char>(s[pos + 2u]);
    const auto b3 = static_cast<unsigned char>(s[pos + 3u]);
    if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
    cp = ((static_cast<std::uint32_t>(b0 & 0x07u)) << 18)
       | ((static_cast<std::uint32_t>(b1 & 0x3fu)) << 12)
       | ((static_cast<std::uint32_t>(b2 & 0x3fu)) << 6)
       | (b3 & 0x3fu);
    if (cp < 0x10000u || cp > 0x10ffffu) return false;
    pos += 4u;
    return true;
  }
  return false;
}

int hex_nibble(char c) noexcept {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

bool query_unescape(std::string_view raw, std::string& out) {
  out.clear();
  out.reserve(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) {
    const char c = raw[i];
    if (c == '+') {
      out.push_back(' ');
    } else if (c == '%') {
      if (i + 2u >= raw.size()) return false;
      const int hi = hex_nibble(raw[i + 1u]);
      const int lo = hex_nibble(raw[i + 2u]);
      if (hi < 0 || lo < 0) return false;
      out.push_back(static_cast<char>((hi << 4) | lo));
      i += 2u;
    } else {
      out.push_back(c);
    }
  }
  return true;
}

std::string normalize_host_lower(std::string_view raw_host) {
  std::string h = generated::detail::to_ascii_lower(trim_whitespace(raw_host));
  while (!h.empty() && h.back() == '.') {
    h.pop_back();
  }
  return h;
}

bool is_forbidden_secret_field(std::string_view key) noexcept {
  return key == "device_secret"
      || key == "device_code"
      || key == "provisioning_code"
      || key == "secret_hash";
}

void walk_pairing_secrets(const generated::JsonValue& val) {
  if (const auto* obj = std::get_if<generated::JsonObjectBox>(&val.value)) {
    for (const auto& kv : obj->get()) {
      if (is_forbidden_secret_field(kv.first)) {
        throw OneSayError(
            generated::ErrorCode::MessageInvalid,
            "message_invalid",
            0,
            "sdk.pairing_secret_violation",
            "companion pairing response unexpectedly contained forbidden secret field '" + kv.first + "'",
            {},
            std::nullopt,
            std::nullopt,
            false);
      }
      walk_pairing_secrets(kv.second);
    }
  } else if (const auto* arr = std::get_if<generated::JsonArrayBox>(&val.value)) {
    for (const auto& item : arr->get()) {
      walk_pairing_secrets(item);
    }
  }
}

} // namespace

std::string normalize_pairing_user_code(std::string_view raw) {
  std::string out;
  out.reserve(kPairingCodeLength);
  std::size_t pos = 0u;
  while (pos < raw.size()) {
    std::uint32_t cp = 0u;
    if (!decode_next_utf8(raw, pos, cp)) {
      throw OneSayError::invalid_input(
          "hardware pairing code contains invalid UTF-8 bytes",
          generated::ErrorCode::PairingCodeInvalid);
    }
    if (is_pairing_separator_codepoint(cp)) {
      continue;
    }
    if (cp > 0x7fu) {
      throw OneSayError::invalid_input(
          "hardware pairing code must contain only Crockford Base32 ASCII characters",
          generated::ErrorCode::PairingCodeInvalid);
    }
    char ch = static_cast<char>(cp);
    if (ch >= 'a' && ch <= 'z') {
      ch = static_cast<char>(ch - 'a' + 'A');
    }
    if (ch == 'O') {
      ch = '0';
    } else if (ch == 'I' || ch == 'L') {
      ch = '1';
    }
    if (kCrockfordAlphabet.find(ch) == std::string_view::npos) {
      throw OneSayError::invalid_input(
          "hardware pairing code contains an invalid character (note: 'U' is not valid in Crockford Base32)",
          generated::ErrorCode::PairingCodeInvalid);
    }
    if (out.size() >= kPairingCodeLength) {
      throw OneSayError::invalid_input(
          "hardware pairing code must be exactly 6 characters",
          generated::ErrorCode::PairingCodeInvalid);
    }
    out.push_back(ch);
  }
  if (out.size() != kPairingCodeLength) {
    throw OneSayError::invalid_input(
        "hardware pairing code must be exactly 6 characters",
        generated::ErrorCode::PairingCodeInvalid);
  }
  return out;
}

std::string format_pairing_user_code(std::string_view raw) {
  const std::string normalized = normalize_pairing_user_code(raw);
  return normalized.substr(0, 3) + "-" + normalized.substr(3);
}

ParsedPairingQrCode parse_pairing_qr_url(
    std::string_view raw_url,
    const std::vector<std::string>& allowed_hosts) {
  const std::string_view trimmed = trim_whitespace(raw_url);
  if (trimmed.empty() || trimmed.size() > kMaxPairingUrlLength) {
    throw OneSayError::invalid_input(
        "pairing QR URL is empty or too long",
        generated::ErrorCode::PairingCodeInvalid);
  }
  if (has_ascii_control(trimmed) || has_any_whitespace(trimmed) || trimmed.find('\\') != std::string_view::npos) {
    throw OneSayError::invalid_input(
        "pairing QR URL contains forbidden control characters, whitespace, or backslashes",
        generated::ErrorCode::PairingCodeInvalid);
  }
  if (trimmed.find('#') != std::string_view::npos) {
    throw OneSayError::invalid_input(
        "pairing QR URL must not contain fragments",
        generated::ErrorCode::PairingCodeInvalid);
  }

  const std::size_t scheme_sep = trimmed.find("://");
  if (scheme_sep == std::string_view::npos || scheme_sep == 0u) {
    throw OneSayError::invalid_input(
        "pairing QR URL is malformed",
        generated::ErrorCode::PairingCodeInvalid);
  }
  const std::string scheme = generated::detail::to_ascii_lower(trimmed.substr(0, scheme_sep));
  const std::string_view rest = trimmed.substr(scheme_sep + 3u);

  const std::size_t q_pos = rest.find('?');
  const std::string_view before_query = q_pos == std::string_view::npos ? rest : rest.substr(0, q_pos);
  const std::string_view raw_query = q_pos == std::string_view::npos ? std::string_view{} : rest.substr(q_pos + 1u);

  const std::size_t slash_pos = before_query.find('/');
  const std::string_view authority = slash_pos == std::string_view::npos ? before_query : before_query.substr(0, slash_pos);
  const std::string_view raw_path = slash_pos == std::string_view::npos ? std::string_view{} : before_query.substr(slash_pos);

  if (authority.empty()) {
    throw OneSayError::invalid_input(
        "pairing QR URL is missing host",
        generated::ErrorCode::PairingCodeInvalid);
  }
  if (authority.find('@') != std::string_view::npos) {
    throw OneSayError::invalid_input(
        "pairing QR URL must not contain embedded credentials",
        generated::ErrorCode::PairingCodeInvalid);
  }

  std::string normalized_host;
  bool is_ipv6_loopback = false;
  if (authority.front() == '[') {
    const std::size_t close = authority.find(']');
    if (close == std::string_view::npos || close <= 1u) {
      throw OneSayError::invalid_input(
          "pairing QR URL IPv6 host is malformed",
          generated::ErrorCode::PairingCodeInvalid);
    }
    const std::string_view inner = authority.substr(1u, close - 1u);
    if (!generated::detail::parse_ipv6_literal(inner, is_ipv6_loopback)) {
      throw OneSayError::invalid_input(
          "pairing QR URL IPv6 host is invalid",
          generated::ErrorCode::PairingCodeInvalid);
    }
    const std::string_view trailing = authority.substr(close + 1u);
    if (!trailing.empty()) {
      if (trailing.front() != ':') {
        throw OneSayError::invalid_input(
            "pairing QR URL port is malformed",
            generated::ErrorCode::PairingCodeInvalid);
      }
      try {
        (void)generated::detail::parse_port(trailing.substr(1u));
      } catch (const std::invalid_argument&) {
        throw OneSayError::invalid_input(
            "pairing QR URL port is invalid",
            generated::ErrorCode::PairingCodeInvalid);
      }
    }
    normalized_host = is_ipv6_loopback ? std::string("::1") : generated::detail::to_ascii_lower(inner);
  } else {
    if (authority.find('[') != std::string_view::npos || authority.find(']') != std::string_view::npos) {
      throw OneSayError::invalid_input(
          "pairing QR URL host is malformed",
          generated::ErrorCode::PairingCodeInvalid);
    }
    const std::size_t colon = authority.find(':');
    std::string_view host_part = authority;
    if (colon != std::string_view::npos) {
      if (authority.find(':', colon + 1u) != std::string_view::npos) {
        throw OneSayError::invalid_input(
            "pairing QR URL host is malformed",
            generated::ErrorCode::PairingCodeInvalid);
      }
      host_part = authority.substr(0, colon);
      try {
        (void)generated::detail::parse_port(authority.substr(colon + 1u));
      } catch (const std::invalid_argument&) {
        throw OneSayError::invalid_input(
            "pairing QR URL port is invalid",
            generated::ErrorCode::PairingCodeInvalid);
      }
    }
    if (!generated::detail::is_valid_hostname(host_part)) {
      throw OneSayError::invalid_input(
          "pairing QR URL hostname is invalid",
          generated::ErrorCode::PairingCodeInvalid);
    }
    normalized_host = normalize_host_lower(host_part);
  }

  const std::string legacy_domain = std::string("onesay") + "." + "io";
  if (normalized_host == legacy_domain || generated::detail::ends_with(normalized_host, "." + legacy_domain)) {
    throw OneSayError::invalid_input(
        "pairing QR URL must not target a retired legacy domain",
        generated::ErrorCode::PairingCodeInvalid);
  }

  const bool is_loopback = is_ipv6_loopback || normalized_host == "localhost" || normalized_host == "127.0.0.1";
  if (!(scheme == "https" || (scheme == "http" && is_loopback))) {
    throw OneSayError::invalid_input(
        "pairing QR URL must use HTTPS (or loopback HTTP for local development)",
        generated::ErrorCode::PairingCodeInvalid);
  }

  if (!allowed_hosts.empty()) {
    bool allowed = false;
    for (const auto& entry : allowed_hosts) {
      if (normalize_host_lower(entry) == normalized_host) {
        allowed = true;
        break;
      }
    }
    if (!allowed) {
      throw OneSayError::invalid_input(
          "pairing QR URL host '" + normalized_host + "' is not in the configured allowed host list",
          generated::ErrorCode::PairingCodeInvalid);
    }
  }

  // Exact path allowlist only (rejects /pair/// or arbitrary paths).
  std::string clean_path;
  if (raw_path == "/pair" || raw_path == "/pair/") {
    clean_path = "/pair";
  } else if (raw_path == "/cloud/pair" || raw_path == "/cloud/pair/") {
    clean_path = "/cloud/pair";
  } else {
    throw OneSayError::invalid_input(
        "pairing QR URL path must be '/pair' or '/cloud/pair/'",
        generated::ErrorCode::PairingCodeInvalid);
  }

  // Strict query parsing rejecting semicolons and duplicate code/user_code parameters.
  std::string raw_code;
  int code_param_count = 0;
  std::size_t q_start = 0u;
  while (q_start < raw_query.size()) {
    const std::size_t amp = raw_query.find('&', q_start);
    const std::string_view part = amp == std::string_view::npos
        ? raw_query.substr(q_start)
        : raw_query.substr(q_start, amp - q_start);
    if (!part.empty()) {
      if (part.find(';') != std::string_view::npos) {
        throw OneSayError::invalid_input(
            "pairing QR URL query string must not contain semicolon separators",
            generated::ErrorCode::PairingCodeInvalid);
      }
      const std::size_t eq = part.find('=');
      const std::string_view k_raw = eq == std::string_view::npos ? part : part.substr(0, eq);
      const std::string_view v_raw = eq == std::string_view::npos ? std::string_view{} : part.substr(eq + 1u);
      std::string k;
      std::string v;
      if (!query_unescape(k_raw, k) || !query_unescape(v_raw, v)) {
        throw OneSayError::invalid_input(
            "pairing QR URL query string contains invalid percent-encoding",
            generated::ErrorCode::PairingCodeInvalid);
      }
      if (k == "code" || k == "user_code") {
        ++code_param_count;
        raw_code = v;
      }
    }
    if (amp == std::string_view::npos) break;
    q_start = amp + 1u;
  }

  if (code_param_count != 1 || raw_code.empty()) {
    throw OneSayError::invalid_input(
        "pairing QR URL must contain exactly one non-empty 'code' or 'user_code' query parameter",
        generated::ErrorCode::PairingCodeInvalid);
  }

  const std::string normalized_code = normalize_pairing_user_code(raw_code);
  ParsedPairingQrCode result;
  result.url = std::string(trimmed);
  result.host = normalized_host;
  result.path = clean_path;
  result.user_code = normalized_code;
  result.formatted_user_code = normalized_code.substr(0, 3) + "-" + normalized_code.substr(3);
  return result;
}

void assert_no_forbidden_pairing_secrets(const generated::JsonValue& parsed) {
  walk_pairing_secrets(parsed);
}

void assert_no_forbidden_pairing_secrets_json(std::string_view raw_body) {
  if (trim_whitespace(raw_body).empty()) {
    return;
  }
  const auto parsed = parse_json(raw_body);
  assert_no_forbidden_pairing_secrets(parsed);
}

} // namespace onesay::control
