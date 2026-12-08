#pragma once
#ifndef ONESAY_CONTROL_PAIRING_HPP
#define ONESAY_CONTROL_PAIRING_HPP

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "onesay/control/generated/generated_models.hpp"

namespace onesay::control {

inline constexpr std::size_t kPairingCodeLength = 6;
inline constexpr std::size_t kMaxPairingUrlLength = 2048;

struct ParsedPairingQrCode {
  std::string url{};
  std::string host{};
  std::string path{};
  std::string user_code{};
  std::string formatted_user_code{};

  bool operator==(const ParsedPairingQrCode& other) const noexcept {
    return url == other.url
        && host == other.host
        && path == other.path
        && user_code == other.user_code
        && formatted_user_code == other.formatted_user_code;
  }

  bool operator!=(const ParsedPairingQrCode& other) const noexcept {
    return !(*this == other);
  }
};

// Normalizes a 6-character Crockford Base32 hardware pairing code:
// strips whitespace, hyphens, underscores, middle dots, bullets, and dashes;
// uppercases ASCII letters and maps O -> 0, I -> 1, L -> 1; rejects U, invalid chars, and wrong lengths.
std::string normalize_pairing_user_code(std::string_view raw);

// Normalizes raw and formats it as "XXX-XXX".
std::string format_pairing_user_code(std::string_view raw);

// Parses and validates an RFC 8628 hardware companion QR pairing URL:
// - Requires HTTPS (or loopback HTTP on localhost / 127.0.0.1 / ::1).
// - Rejects embedded credentials, #fragments, retired legacy domains, duplicate code/user_code
//   query parameters, and any path outside exact allowlist (/pair, /pair/, /cloud/pair, /cloud/pair/).
// - Optional allowed_hosts pins the normalized lowercase hostname.
ParsedPairingQrCode parse_pairing_qr_url(
    std::string_view raw_url,
    const std::vector<std::string>& allowed_hosts = {});

// Recursively verifies that a companion pairing response payload contains zero forbidden
// secret fields (device_secret, device_code, provisioning_code, secret_hash).
void assert_no_forbidden_pairing_secrets(const generated::JsonValue& parsed);
void assert_no_forbidden_pairing_secrets_json(std::string_view raw_body);

} // namespace onesay::control

#endif // ONESAY_CONTROL_PAIRING_HPP
