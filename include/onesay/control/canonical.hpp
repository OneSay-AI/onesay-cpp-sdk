#pragma once
#ifndef ONESAY_CONTROL_CANONICAL_HPP
#define ONESAY_CONTROL_CANONICAL_HPP

#include <cstdint>
#include <string>
#include <string_view>

#include "onesay/control/generated/generated_models.hpp"

namespace onesay::control {

inline constexpr std::string_view kConsentDomainPrefix = "onesay.consent.action.v1\n";
inline constexpr std::int64_t kMaxSafeConsentInt = 9007199254740991LL;

struct CanonicalOptions {
  bool allow_negative_or_floating_numbers{false};
};

// Deterministic canonical JSON serializer:
// - Object keys sorted in raw unsigned UTF-8 byte order.
// - Strings escaped with short control escapes plus <, >, &, U+2028, and U+2029.
// - Zero extraneous whitespace; strict non-negative safe integers by default.
std::string canonical_json(
    const generated::JsonValue& value,
    CanonicalOptions options = {});

// Parses raw UTF-8 JSON and returns its deterministic canonical JSON form.
std::string canonical_json_from_str(
    std::string_view raw_json,
    CanonicalOptions options = {});

// Computes sha256(utf8(domain_prefix + canonical_json(value))).
std::string consent_digest(
    const generated::JsonValue& value,
    std::string_view domain_prefix = kConsentDomainPrefix);

// Parses raw JSON, canonicalizes under strict Consent rules, and computes SHA-256 hex digest.
std::string consent_digest_from_json(
    std::string_view raw_json,
    std::string_view domain_prefix = kConsentDomainPrefix);

// Computes sha256(utf8(domain_prefix + canonical_json_text)).
std::string consent_digest_from_canonical_json(
    std::string_view canonical_json_text,
    std::string_view domain_prefix = kConsentDomainPrefix);

// Canonical positive 64-bit decimal authority revision ("1" .. "9223372036854775807").
class AuthorityRevision {
 public:
  static bool is_valid(std::string_view raw) noexcept;
  static AuthorityRevision parse(std::string_view raw);
  static AuthorityRevision parse_json(std::string_view raw_json);
  static int compare(std::string_view left, std::string_view right);

  std::int64_t value() const noexcept { return value_; }
  const std::string& wire() const noexcept { return wire_; }

  bool operator==(const AuthorityRevision& other) const noexcept { return value_ == other.value_; }
  bool operator!=(const AuthorityRevision& other) const noexcept { return value_ != other.value_; }
  bool operator<(const AuthorityRevision& other) const noexcept { return value_ < other.value_; }
  bool operator<=(const AuthorityRevision& other) const noexcept { return value_ <= other.value_; }
  bool operator>(const AuthorityRevision& other) const noexcept { return value_ > other.value_; }
  bool operator>=(const AuthorityRevision& other) const noexcept { return value_ >= other.value_; }

 private:
  AuthorityRevision(std::int64_t value, std::string wire)
      : value_(value), wire_(std::move(wire)) {}

  std::int64_t value_{0};
  std::string wire_{};
};

bool is_valid_authority_revision(std::string_view raw) noexcept;
std::int64_t parse_authority_revision(std::string_view raw);
int compare_authority_revisions(std::string_view left, std::string_view right);
std::int64_t parse_authority_revision_json(std::string_view raw_json);

} // namespace onesay::control

#endif // ONESAY_CONTROL_CANONICAL_HPP
