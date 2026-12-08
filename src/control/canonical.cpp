#include "onesay/control/canonical.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <vector>

#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/json.hpp"

namespace onesay::control {

namespace {

using generated::JsonArrayBox;
using generated::JsonObjectBox;
using generated::JsonValue;

bool utf8_byte_less(const std::string& a, const std::string& b) noexcept {
  const std::size_t min_len = a.size() < b.size() ? a.size() : b.size();
  const int cmp = min_len > 0u ? std::memcmp(a.data(), b.data(), min_len) : 0;
  if (cmp != 0) return cmp < 0;
  return a.size() < b.size();
}

void append_canonical_string(std::string& out, std::string_view s) {
  if (!is_valid_utf8(s)) {
    throw OneSayError::invalid_input(
        "canonical JSON requires valid UTF-8 strings",
        generated::ErrorCode::ConsentRequestMismatch);
  }
  out.push_back('"');
  std::size_t i = 0u;
  const std::size_t n = s.size();
  while (i < n) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80u) {
      switch (b0) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\t': out += "\\t"; break;
        case '\n': out += "\\n"; break;
        case '\f': out += "\\f"; break;
        case '\r': out += "\\r"; break;
        case '<': out += "\\u003c"; break;
        case '>': out += "\\u003e"; break;
        case '&': out += "\\u0026"; break;
        default:
          if (b0 < 0x20u) {
            char esc[8]{};
            std::snprintf(esc, sizeof(esc), "\\u%04x", static_cast<unsigned int>(b0));
            out += esc;
          } else {
            out.push_back(static_cast<char>(b0));
          }
          break;
      }
      ++i;
      continue;
    }
    // Check 3-byte UTF-8 sequences for U+2028 (0xe2 0x80 0xa8) and U+2029 (0xe2 0x80 0xa9).
    if (b0 == 0xe2u && i + 2u < n
        && static_cast<unsigned char>(s[i + 1u]) == 0x80u) {
      const auto b2 = static_cast<unsigned char>(s[i + 2u]);
      if (b2 == 0xa8u) {
        out += "\\u2028";
        i += 3u;
        continue;
      }
      if (b2 == 0xa9u) {
        out += "\\u2029";
        i += 3u;
        continue;
      }
    }
    out.push_back(static_cast<char>(b0));
    ++i;
  }
  out.push_back('"');
}

void append_canonical_double(std::string& out, double d, bool allow_float_or_neg) {
  if (!std::isfinite(d)) {
    throw OneSayError::invalid_input(
        "canonical JSON does not permit NaN or infinite numbers",
        generated::ErrorCode::ConsentRequestMismatch);
  }
  if (!allow_float_or_neg) {
    if (std::signbit(d) || d < 0.0 || d > static_cast<double>(kMaxSafeConsentInt) || std::trunc(d) != d) {
      throw OneSayError::invalid_input(
          "canonical Consent JSON requires non-negative safe integers",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    out += std::to_string(static_cast<std::int64_t>(d));
    return;
  }
  if (d == 0.0) {
    out.push_back('0');
    return;
  }
  if (std::trunc(d) == d
      && d >= -static_cast<double>(kMaxSafeConsentInt)
      && d <= static_cast<double>(kMaxSafeConsentInt)) {
    out += std::to_string(static_cast<std::int64_t>(d));
    return;
  }
  std::ostringstream oss;
  oss.imbue(std::locale::classic());
  oss << std::setprecision(17) << d;
  out += oss.str();
}

void append_canonical_value(std::string& out, const JsonValue& v, bool allow_float_or_neg) {
  if (std::holds_alternative<std::nullptr_t>(v.value)) {
    out += "null";
  } else if (const auto* b = std::get_if<bool>(&v.value)) {
    out += (*b ? "true" : "false");
  } else if (const auto* iv = std::get_if<std::int64_t>(&v.value)) {
    if (!allow_float_or_neg && (*iv < 0 || *iv > kMaxSafeConsentInt)) {
      throw OneSayError::invalid_input(
          "canonical Consent JSON requires non-negative safe integers",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    out += std::to_string(*iv);
  } else if (const auto* dv = std::get_if<double>(&v.value)) {
    append_canonical_double(out, *dv, allow_float_or_neg);
  } else if (const auto* sv = std::get_if<std::string>(&v.value)) {
    append_canonical_string(out, *sv);
  } else if (const auto* av = std::get_if<JsonArrayBox>(&v.value)) {
    out.push_back('[');
    const auto& items = av->get();
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (i > 0u) out.push_back(',');
      append_canonical_value(out, items[i], allow_float_or_neg);
    }
    out.push_back(']');
  } else if (const auto* ov = std::get_if<JsonObjectBox>(&v.value)) {
    const auto& entries = ov->get();
    std::vector<const std::pair<const std::string, JsonValue>*> sorted;
    sorted.reserve(entries.size());
    for (const auto& kv : entries) {
      sorted.push_back(&kv);
    }
    std::sort(sorted.begin(), sorted.end(), [](const auto* lhs, const auto* rhs) {
      return utf8_byte_less(lhs->first, rhs->first);
    });
    out.push_back('{');
    for (std::size_t i = 0; i < sorted.size(); ++i) {
      if (i > 0u) out.push_back(',');
      append_canonical_string(out, sorted[i]->first);
      out.push_back(':');
      append_canonical_value(out, sorted[i]->second, allow_float_or_neg);
    }
    out.push_back('}');
  }
}

bool try_parse_authority_revision_int64(std::string_view raw, std::int64_t& out) noexcept {
  if (raw.empty() || raw.size() > 19u) return false;
  if (raw[0] < '1' || raw[0] > '9') return false;
  std::uint64_t acc = 0u;
  constexpr std::uint64_t kMax = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  for (char ch : raw) {
    if (ch < '0' || ch > '9') return false;
    const auto digit = static_cast<std::uint64_t>(ch - '0');
    if (acc > (kMax - digit) / 10u) return false;
    acc = acc * 10u + digit;
  }
  if (acc < 1u) return false;
  out = static_cast<std::int64_t>(acc);
  return true;
}

} // namespace

std::string canonical_json(const generated::JsonValue& value, CanonicalOptions options) {
  std::string out;
  append_canonical_value(out, value, options.allow_negative_or_floating_numbers);
  return out;
}

std::string canonical_json_from_str(std::string_view raw_json, CanonicalOptions options) {
  const auto parsed = parse_json(raw_json);
  return canonical_json(parsed, options);
}

std::string consent_digest(const generated::JsonValue& value, std::string_view domain_prefix) {
  const std::string canonical = canonical_json(value, CanonicalOptions{false});
  return consent_digest_from_canonical_json(canonical, domain_prefix);
}

std::string consent_digest_from_json(std::string_view raw_json, std::string_view domain_prefix) {
  const std::string canonical = canonical_json_from_str(raw_json, CanonicalOptions{false});
  return consent_digest_from_canonical_json(canonical, domain_prefix);
}

std::string consent_digest_from_canonical_json(
    std::string_view canonical_json_text,
    std::string_view domain_prefix) {
  std::string payload;
  payload.reserve(domain_prefix.size() + canonical_json_text.size());
  payload.append(domain_prefix.data(), domain_prefix.size());
  payload.append(canonical_json_text.data(), canonical_json_text.size());
  return sha256_hex(payload);
}

bool AuthorityRevision::is_valid(std::string_view raw) noexcept {
  std::int64_t dummy = 0;
  return try_parse_authority_revision_int64(raw, dummy);
}

AuthorityRevision AuthorityRevision::parse(std::string_view raw) {
  std::int64_t parsed = 0;
  if (!try_parse_authority_revision_int64(raw, parsed)) {
    throw OneSayError::invalid_input(
        "authority revision must be a positive base-10 int64 string without sign or leading zeros");
  }
  return AuthorityRevision(parsed, std::string(raw));
}

AuthorityRevision AuthorityRevision::parse_json(std::string_view raw_json) {
  const auto val = ::onesay::control::parse_json(raw_json);
  const auto* str = std::get_if<std::string>(&val.value);
  if (!str) {
    throw OneSayError::invalid_input("authority revision wire value must be a JSON string");
  }
  return parse(*str);
}

int AuthorityRevision::compare(std::string_view left, std::string_view right) {
  const auto l = parse(left);
  const auto r = parse(right);
  if (l.value() < r.value()) return -1;
  if (l.value() > r.value()) return 1;
  return 0;
}

bool is_valid_authority_revision(std::string_view raw) noexcept {
  return AuthorityRevision::is_valid(raw);
}

std::int64_t parse_authority_revision(std::string_view raw) {
  return AuthorityRevision::parse(raw).value();
}

int compare_authority_revisions(std::string_view left, std::string_view right) {
  return AuthorityRevision::compare(left, right);
}

std::int64_t parse_authority_revision_json(std::string_view raw_json) {
  return AuthorityRevision::parse_json(raw_json).value();
}

} // namespace onesay::control
