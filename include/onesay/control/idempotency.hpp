#pragma once
#ifndef ONESAY_CONTROL_IDEMPOTENCY_HPP
#define ONESAY_CONTROL_IDEMPOTENCY_HPP

#include <cstddef>
#include <string>
#include <string_view>

namespace onesay::control {

inline constexpr std::size_t kIdempotencyKeyMinLength = 8;
inline constexpr std::size_t kIdempotencyKeyMaxLength = 255;

// Returns true iff key strictly satisfies the canonical OpenAPI Idempotency-Key schema:
// 8..255 ASCII characters matching ^[A-Za-z0-9._:-]+$.
bool is_valid_idempotency_key(std::string_view key) noexcept;

// Validates key against the canonical schema or throws non-retryable OneSayError.
std::string validate_idempotency_key(std::string_view key);

// Generates a fresh CSPRNG RFC 4122 UUIDv4-backed Idempotency-Key with sanitized prefix.
std::string generate_idempotency_key(std::string_view prefix = "onesay");

// Derives the deterministic HTTP 202 room-preparation retry key "<base_key>:ready-<attempt>"
// and validates it against the 255-byte ceiling.
std::string derive_room_preparation_key(std::string_view base_key, int attempt);

} // namespace onesay::control

#endif // ONESAY_CONTROL_IDEMPOTENCY_HPP
