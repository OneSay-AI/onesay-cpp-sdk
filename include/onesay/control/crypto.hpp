#pragma once
#ifndef ONESAY_CONTROL_CRYPTO_HPP
#define ONESAY_CONTROL_CRYPTO_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace onesay::control {

inline constexpr std::size_t kSha256DigestSize = 32;

// Securely wipes memory using volatile byte writes and a compiler memory barrier
// so optimizing compilers cannot eliminate the zeroization.
void secure_zeroize(void* ptr, std::size_t len) noexcept;
void secure_zeroize(std::string& value) noexcept;
void secure_zeroize(std::vector<std::uint8_t>& value) noexcept;

// Constant-time byte comparison (returns false on mismatched length without early content exit).
bool constant_time_equal(const std::uint8_t* a, std::size_t a_len,
                         const std::uint8_t* b, std::size_t b_len) noexcept;
bool constant_time_equal(std::string_view a, std::string_view b) noexcept;
bool constant_time_equal(const std::vector<std::uint8_t>& a,
                         const std::vector<std::uint8_t>& b) noexcept;

// RFC 6234 SHA-256.
std::array<std::uint8_t, kSha256DigestSize> sha256(const std::uint8_t* data, std::size_t len) noexcept;
std::array<std::uint8_t, kSha256DigestSize> sha256(std::string_view data) noexcept;
std::string sha256_hex(const std::uint8_t* data, std::size_t len);
std::string sha256_hex(std::string_view data);
std::string to_hex_lower(const std::uint8_t* data, std::size_t len);

// RFC 2104 HMAC-SHA256.
std::array<std::uint8_t, kSha256DigestSize> hmac_sha256(
    const std::uint8_t* key, std::size_t key_len,
    const std::uint8_t* data, std::size_t data_len) noexcept;
std::array<std::uint8_t, kSha256DigestSize> hmac_sha256(
    const std::vector<std::uint8_t>& key,
    std::string_view data) noexcept;

// RFC 5869 HKDF-SHA256. Throws std::invalid_argument if ikm is empty or output_len is 0 or > 255*32.
std::vector<std::uint8_t> hkdf_sha256(
    const std::vector<std::uint8_t>& ikm,
    const std::vector<std::uint8_t>& salt,
    const std::vector<std::uint8_t>& info,
    std::size_t output_len);

// Strict RFC 4648 Base64 and Base64URL helpers.
std::string base64_encode(const std::uint8_t* data, std::size_t len);
std::string base64_encode(const std::vector<std::uint8_t>& data);
std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view encoded, bool allow_unpadded = false);
std::string base64url_encode(const std::uint8_t* data, std::size_t len);
std::optional<std::vector<std::uint8_t>> base64url_decode(std::string_view encoded);

// Cryptographically secure OS random bytes (BCryptGenRandom on Windows, getrandom or /dev/urandom on POSIX).
void random_bytes(std::uint8_t* out, std::size_t len);

} // namespace onesay::control

#endif // ONESAY_CONTROL_CRYPTO_HPP
