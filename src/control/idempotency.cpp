#include "onesay/control/idempotency.hpp"

#include <cstdio>
#include <cstdint>

#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_spec.hpp"

namespace onesay::control {

bool is_valid_idempotency_key(std::string_view key) noexcept {
  if (key.size() < kIdempotencyKeyMinLength || key.size() > kIdempotencyKeyMaxLength) {
    return false;
  }
  for (char ch : key) {
    const bool is_digit = ch >= '0' && ch <= '9';
    const bool is_upper = ch >= 'A' && ch <= 'Z';
    const bool is_lower = ch >= 'a' && ch <= 'z';
    const bool is_punct = ch == '.' || ch == '_' || ch == ':' || ch == '-';
    if (!(is_digit || is_upper || is_lower || is_punct)) {
      return false;
    }
  }
  return true;
}

std::string validate_idempotency_key(std::string_view key) {
  if (!is_valid_idempotency_key(key)) {
    throw OneSayError::invalid_input(
        std::string(generated::kIdempotencyKeyHeader)
        + " must be 8..255 ASCII characters matching [A-Za-z0-9._:-]+");
  }
  return std::string(key);
}

std::string generate_idempotency_key(std::string_view prefix) {
  std::string sanitized;
  sanitized.reserve(32);
  for (char ch : prefix) {
    if (sanitized.size() >= 32u) break;
    const bool ok = (ch >= '0' && ch <= '9')
                 || (ch >= 'A' && ch <= 'Z')
                 || (ch >= 'a' && ch <= 'z')
                 || ch == '-' || ch == '_';
    if (ok) {
      sanitized.push_back(ch);
    }
  }
  if (sanitized.empty()) {
    sanitized = "onesay";
  }

  std::uint8_t uuid[16]{};
  random_bytes(uuid, sizeof(uuid));
  uuid[6] = static_cast<std::uint8_t>((uuid[6] & 0x0fu) | 0x40u); // UUIDv4
  uuid[8] = static_cast<std::uint8_t>((uuid[8] & 0x3fu) | 0x80u); // RFC 4122 variant

  char buf[40]{};
  std::snprintf(
      buf, sizeof(buf),
      "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
      uuid[0], uuid[1], uuid[2], uuid[3],
      uuid[4], uuid[5],
      uuid[6], uuid[7],
      uuid[8], uuid[9],
      uuid[10], uuid[11], uuid[12], uuid[13], uuid[14], uuid[15]);
  return sanitized + "-" + std::string(buf);
}

std::string derive_room_preparation_key(std::string_view base_key, int attempt) {
  const std::string valid_base = validate_idempotency_key(base_key);
  if (attempt < 1) {
    throw OneSayError::invalid_input("room preparation attempt number must be >= 1");
  }
  const std::string derived = valid_base + ":ready-" + std::to_string(attempt);
  return validate_idempotency_key(derived);
}

} // namespace onesay::control
