#include "onesay/control/crypto.hpp"

#include <atomic>
#include <cstring>
#include <stdexcept>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/random.h>
#endif
#endif

namespace onesay::control {

namespace {

inline constexpr std::uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline constexpr std::uint32_t rotr32(std::uint32_t x, unsigned int n) noexcept {
  return (x >> n) | (x << (32u - n));
}

struct Sha256State {
  std::uint32_t h[8] = {
      0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
      0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
  };
  std::uint8_t block[64]{};
  std::size_t block_len{0};
  std::uint64_t total_bytes{0};

  void compress(const std::uint8_t chunk[64]) noexcept {
    std::uint32_t w[64]{};
    for (std::size_t i = 0; i < 16; ++i) {
      w[i] = (static_cast<std::uint32_t>(chunk[i * 4]) << 24)
           | (static_cast<std::uint32_t>(chunk[i * 4 + 1]) << 16)
           | (static_cast<std::uint32_t>(chunk[i * 4 + 2]) << 8)
           | static_cast<std::uint32_t>(chunk[i * 4 + 3]);
    }
    for (std::size_t i = 16; i < 64; ++i) {
      const std::uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const std::uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    std::uint32_t a = h[0];
    std::uint32_t b = h[1];
    std::uint32_t c = h[2];
    std::uint32_t d = h[3];
    std::uint32_t e = h[4];
    std::uint32_t f = h[5];
    std::uint32_t g = h[6];
    std::uint32_t hh = h[7];

    for (std::size_t i = 0; i < 64; ++i) {
      const std::uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
      const std::uint32_t ch = (e & f) ^ ((~e) & g);
      const std::uint32_t temp1 = hh + s1 + ch + kSha256K[i] + w[i];
      const std::uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
      const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const std::uint32_t temp2 = s0 + maj;

      hh = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }

    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
    h[5] += f;
    h[6] += g;
    h[7] += hh;

    secure_zeroize(w, sizeof(w));
  }

  void update(const std::uint8_t* data, std::size_t len) noexcept {
    if (len == 0 || data == nullptr) return;
    total_bytes += static_cast<std::uint64_t>(len);
    std::size_t offset = 0;
    if (block_len > 0) {
      const std::size_t need = 64 - block_len;
      const std::size_t take = len < need ? len : need;
      std::memcpy(block + block_len, data, take);
      block_len += take;
      offset += take;
      if (block_len == 64) {
        compress(block);
        block_len = 0;
      }
    }
    while (offset + 64 <= len) {
      compress(data + offset);
      offset += 64;
    }
    if (offset < len) {
      block_len = len - offset;
      std::memcpy(block, data + offset, block_len);
    }
  }

  std::array<std::uint8_t, kSha256DigestSize> finish() noexcept {
    const std::uint64_t total_bits = total_bytes * 8u;
    block[block_len++] = 0x80u;
    if (block_len > 56u) {
      if (block_len < 64u) {
        std::memset(block + block_len, 0, 64u - block_len);
      }
      compress(block);
      block_len = 0u;
    }
    if (block_len < 56u) {
      std::memset(block + block_len, 0, 56u - block_len);
    }
    for (std::size_t i = 0; i < 8; ++i) {
      block[56 + i] = static_cast<std::uint8_t>((total_bits >> ((7u - i) * 8u)) & 0xffu);
    }
    compress(block);

    std::array<std::uint8_t, kSha256DigestSize> digest{};
    for (std::size_t i = 0; i < 8; ++i) {
      digest[i * 4] = static_cast<std::uint8_t>((h[i] >> 24) & 0xffu);
      digest[i * 4 + 1] = static_cast<std::uint8_t>((h[i] >> 16) & 0xffu);
      digest[i * 4 + 2] = static_cast<std::uint8_t>((h[i] >> 8) & 0xffu);
      digest[i * 4 + 3] = static_cast<std::uint8_t>(h[i] & 0xffu);
    }
    secure_zeroize(block, sizeof(block));
    secure_zeroize(h, sizeof(h));
    return digest;
  }
};

int decode_base64_char(unsigned char ch, bool url_safe) noexcept {
  if (ch >= 'A' && ch <= 'Z') return static_cast<int>(ch - 'A');
  if (ch >= 'a' && ch <= 'z') return static_cast<int>(ch - 'a' + 26);
  if (ch >= '0' && ch <= '9') return static_cast<int>(ch - '0' + 52);
  if (!url_safe) {
    if (ch == '+') return 62;
    if (ch == '/') return 63;
  } else {
    if (ch == '-') return 62;
    if (ch == '_') return 63;
  }
  return -1;
}

std::string base64_encode_impl(const std::uint8_t* data, std::size_t len, bool url_safe, bool pad) {
  static constexpr char kStdTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  static constexpr char kUrlTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  const char* table = url_safe ? kUrlTable : kStdTable;

  std::string out;
  out.reserve(((len + 2u) / 3u) * 4u);
  std::size_t i = 0;
  while (i + 3u <= len) {
    const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16)
                          | (static_cast<std::uint32_t>(data[i + 1]) << 8)
                          | static_cast<std::uint32_t>(data[i + 2]);
    out.push_back(table[(n >> 18) & 0x3fu]);
    out.push_back(table[(n >> 12) & 0x3fu]);
    out.push_back(table[(n >> 6) & 0x3fu]);
    out.push_back(table[n & 0x3fu]);
    i += 3u;
  }
  const std::size_t rem = len - i;
  if (rem == 1u) {
    const std::uint32_t n = static_cast<std::uint32_t>(data[i]) << 16;
    out.push_back(table[(n >> 18) & 0x3fu]);
    out.push_back(table[(n >> 12) & 0x3fu]);
    if (pad) {
      out.push_back('=');
      out.push_back('=');
    }
  } else if (rem == 2u) {
    const std::uint32_t n = (static_cast<std::uint32_t>(data[i]) << 16)
                          | (static_cast<std::uint32_t>(data[i + 1]) << 8);
    out.push_back(table[(n >> 18) & 0x3fu]);
    out.push_back(table[(n >> 12) & 0x3fu]);
    out.push_back(table[(n >> 6) & 0x3fu]);
    if (pad) {
      out.push_back('=');
    }
  }
  return out;
}

std::optional<std::vector<std::uint8_t>> base64_decode_impl(
    std::string_view encoded, bool url_safe, bool allow_unpadded) {
  if (encoded.empty()) {
    return std::vector<std::uint8_t>{};
  }
  std::size_t pad_count = 0;
  while (pad_count < encoded.size() && encoded[encoded.size() - 1u - pad_count] == '=') {
    ++pad_count;
  }
  if (pad_count > 2u) {
    return std::nullopt;
  }
  if (pad_count > 0u) {
    if (encoded.size() % 4u != 0u) {
      return std::nullopt;
    }
  } else {
    const std::size_t rem = encoded.size() % 4u;
    if (rem == 1u) {
      return std::nullopt;
    }
    if (rem != 0u && !allow_unpadded) {
      return std::nullopt;
    }
  }

  const std::size_t body_len = encoded.size() - pad_count;
  std::vector<std::uint8_t> out;
  out.reserve((body_len * 3u) / 4u + 2u);

  std::size_t i = 0;
  while (i + 4u <= body_len) {
    const int v0 = decode_base64_char(static_cast<unsigned char>(encoded[i]), url_safe);
    const int v1 = decode_base64_char(static_cast<unsigned char>(encoded[i + 1u]), url_safe);
    const int v2 = decode_base64_char(static_cast<unsigned char>(encoded[i + 2u]), url_safe);
    const int v3 = decode_base64_char(static_cast<unsigned char>(encoded[i + 3u]), url_safe);
    if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) {
      return std::nullopt;
    }
    const std::uint32_t n = (static_cast<std::uint32_t>(v0) << 18)
                          | (static_cast<std::uint32_t>(v1) << 12)
                          | (static_cast<std::uint32_t>(v2) << 6)
                          | static_cast<std::uint32_t>(v3);
    out.push_back(static_cast<std::uint8_t>((n >> 16) & 0xffu));
    out.push_back(static_cast<std::uint8_t>((n >> 8) & 0xffu));
    out.push_back(static_cast<std::uint8_t>(n & 0xffu));
    i += 4u;
  }

  const std::size_t rem = body_len - i;
  if (rem == 1u) {
    return std::nullopt;
  }
  if (rem == 2u) {
    if (pad_count != 0u && pad_count != 2u) {
      return std::nullopt;
    }
    const int v0 = decode_base64_char(static_cast<unsigned char>(encoded[i]), url_safe);
    const int v1 = decode_base64_char(static_cast<unsigned char>(encoded[i + 1u]), url_safe);
    if (v0 < 0 || v1 < 0) {
      return std::nullopt;
    }
    // RFC 4648 canonical check: trailing 4 unused bits must be zero.
    if ((v1 & 0x0f) != 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<std::uint8_t>((v0 << 2) | (v1 >> 4)));
  } else if (rem == 3u) {
    if (pad_count != 0u && pad_count != 1u) {
      return std::nullopt;
    }
    const int v0 = decode_base64_char(static_cast<unsigned char>(encoded[i]), url_safe);
    const int v1 = decode_base64_char(static_cast<unsigned char>(encoded[i + 1u]), url_safe);
    const int v2 = decode_base64_char(static_cast<unsigned char>(encoded[i + 2u]), url_safe);
    if (v0 < 0 || v1 < 0 || v2 < 0) {
      return std::nullopt;
    }
    // RFC 4648 canonical check: trailing 2 unused bits must be zero.
    if ((v2 & 0x03) != 0) {
      return std::nullopt;
    }
    out.push_back(static_cast<std::uint8_t>((v0 << 2) | (v1 >> 4)));
    out.push_back(static_cast<std::uint8_t>(((v1 & 0x0f) << 4) | (v2 >> 2)));
  } else if (pad_count != 0u) {
    return std::nullopt;
  }

  return out;
}

} // namespace

void secure_zeroize(void* ptr, std::size_t len) noexcept {
  if (ptr == nullptr || len == 0u) return;
  volatile unsigned char* p = static_cast<volatile unsigned char*>(ptr);
  for (std::size_t i = 0; i < len; ++i) {
    p[i] = 0u;
  }
  std::atomic_signal_fence(std::memory_order_seq_cst);
}

void secure_zeroize(std::string& value) noexcept {
  if (!value.empty()) {
    secure_zeroize(value.data(), value.size());
  }
  value.clear();
}

void secure_zeroize(std::vector<std::uint8_t>& value) noexcept {
  if (!value.empty()) {
    secure_zeroize(value.data(), value.size());
  }
  value.clear();
}

bool constant_time_equal(const std::uint8_t* a, std::size_t a_len,
                         const std::uint8_t* b, std::size_t b_len) noexcept {
  if (a_len != b_len) {
    return false;
  }
  if (a_len == 0u) {
    return true;
  }
  if (a == nullptr || b == nullptr) {
    return false;
  }
  unsigned int diff = 0u;
  for (std::size_t i = 0; i < a_len; ++i) {
    diff |= static_cast<unsigned int>(a[i] ^ b[i]);
  }
  return diff == 0u;
}

bool constant_time_equal(std::string_view a, std::string_view b) noexcept {
  return constant_time_equal(
      reinterpret_cast<const std::uint8_t*>(a.data()), a.size(),
      reinterpret_cast<const std::uint8_t*>(b.data()), b.size());
}

bool constant_time_equal(const std::vector<std::uint8_t>& a,
                         const std::vector<std::uint8_t>& b) noexcept {
  return constant_time_equal(a.data(), a.size(), b.data(), b.size());
}

std::array<std::uint8_t, kSha256DigestSize> sha256(const std::uint8_t* data, std::size_t len) noexcept {
  Sha256State st;
  st.update(data, len);
  return st.finish();
}

std::array<std::uint8_t, kSha256DigestSize> sha256(std::string_view data) noexcept {
  return sha256(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
}

std::string to_hex_lower(const std::uint8_t* data, std::size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(len * 2u);
  for (std::size_t i = 0; i < len; ++i) {
    out.push_back(kHex[(data[i] >> 4) & 0x0fu]);
    out.push_back(kHex[data[i] & 0x0fu]);
  }
  return out;
}

std::string sha256_hex(const std::uint8_t* data, std::size_t len) {
  const auto digest = sha256(data, len);
  return to_hex_lower(digest.data(), digest.size());
}

std::string sha256_hex(std::string_view data) {
  return sha256_hex(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
}

std::array<std::uint8_t, kSha256DigestSize> hmac_sha256(
    const std::uint8_t* key, std::size_t key_len,
    const std::uint8_t* data, std::size_t data_len) noexcept {
  std::uint8_t key_block[64]{};
  if (key != nullptr && key_len > 64u) {
    auto hashed = sha256(key, key_len);
    std::memcpy(key_block, hashed.data(), hashed.size());
    secure_zeroize(hashed.data(), hashed.size());
  } else if (key != nullptr && key_len > 0u) {
    std::memcpy(key_block, key, key_len);
  }

  std::uint8_t ipad[64]{};
  std::uint8_t opad[64]{};
  for (std::size_t i = 0; i < 64u; ++i) {
    ipad[i] = static_cast<std::uint8_t>(key_block[i] ^ 0x36u);
    opad[i] = static_cast<std::uint8_t>(key_block[i] ^ 0x5cu);
  }

  Sha256State inner;
  inner.update(ipad, sizeof(ipad));
  inner.update(data, data_len);
  auto inner_digest = inner.finish();

  Sha256State outer;
  outer.update(opad, sizeof(opad));
  outer.update(inner_digest.data(), inner_digest.size());
  const auto result = outer.finish();

  secure_zeroize(key_block, sizeof(key_block));
  secure_zeroize(ipad, sizeof(ipad));
  secure_zeroize(opad, sizeof(opad));
  secure_zeroize(inner_digest.data(), inner_digest.size());
  return result;
}

std::array<std::uint8_t, kSha256DigestSize> hmac_sha256(
    const std::vector<std::uint8_t>& key,
    std::string_view data) noexcept {
  return hmac_sha256(
      key.data(), key.size(),
      reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
}

std::vector<std::uint8_t> hkdf_sha256(
    const std::vector<std::uint8_t>& ikm,
    const std::vector<std::uint8_t>& salt,
    const std::vector<std::uint8_t>& info,
    std::size_t output_len) {
  if (ikm.empty()) {
    throw std::invalid_argument("HKDF input keying material must not be empty");
  }
  if (output_len == 0u || output_len > 255u * kSha256DigestSize) {
    throw std::invalid_argument("HKDF output length out of range");
  }

  std::vector<std::uint8_t> effective_salt = salt;
  if (effective_salt.empty()) {
    effective_salt.assign(kSha256DigestSize, 0u);
  }

  // HKDF-Extract: PRK = HMAC-SHA256(salt, IKM)
  auto prk = hmac_sha256(effective_salt.data(), effective_salt.size(), ikm.data(), ikm.size());
  secure_zeroize(effective_salt);

  // HKDF-Expand: T(i) = HMAC-SHA256(PRK, T(i-1) || info || byte(i))
  std::vector<std::uint8_t> okm;
  okm.reserve(output_len);
  std::vector<std::uint8_t> prev;
  std::vector<std::uint8_t> expand_input;
  const std::size_t blocks = (output_len + kSha256DigestSize - 1u) / kSha256DigestSize;
  for (std::size_t counter = 1u; counter <= blocks; ++counter) {
    expand_input.clear();
    expand_input.reserve(prev.size() + info.size() + 1u);
    expand_input.insert(expand_input.end(), prev.begin(), prev.end());
    expand_input.insert(expand_input.end(), info.begin(), info.end());
    expand_input.push_back(static_cast<std::uint8_t>(counter));

    auto block = hmac_sha256(prk.data(), prk.size(), expand_input.data(), expand_input.size());
    const std::size_t remaining = output_len - okm.size();
    const std::size_t take = remaining < block.size() ? remaining : block.size();
    okm.insert(okm.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(take));

    secure_zeroize(prev);
    prev.assign(block.begin(), block.end());
    secure_zeroize(block.data(), block.size());
    secure_zeroize(expand_input);
  }

  secure_zeroize(prev);
  secure_zeroize(prk.data(), prk.size());
  return okm;
}

std::string base64_encode(const std::uint8_t* data, std::size_t len) {
  return base64_encode_impl(data, len, false, true);
}

std::string base64_encode(const std::vector<std::uint8_t>& data) {
  return base64_encode(data.data(), data.size());
}

std::optional<std::vector<std::uint8_t>> base64_decode(std::string_view encoded, bool allow_unpadded) {
  return base64_decode_impl(encoded, false, allow_unpadded);
}

std::string base64url_encode(const std::uint8_t* data, std::size_t len) {
  return base64_encode_impl(data, len, true, false);
}

std::optional<std::vector<std::uint8_t>> base64url_decode(std::string_view encoded) {
  return base64_decode_impl(encoded, true, true);
}

void random_bytes(std::uint8_t* out, std::size_t len) {
  if (len == 0u) return;
  if (out == nullptr) {
    throw std::invalid_argument("random_bytes output buffer must not be null");
  }
#if defined(_WIN32)
  const NTSTATUS status = BCryptGenRandom(
      nullptr,
      static_cast<PUCHAR>(out),
      static_cast<ULONG>(len),
      BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  if (status != 0) {
    throw std::runtime_error("OS cryptographic random number generator failed");
  }
#else
  std::size_t filled = 0u;
#if defined(__linux__)
  while (filled < len) {
    const ssize_t n = ::getrandom(out + filled, len - filled, 0);
    if (n > 0) {
      filled += static_cast<std::size_t>(n);
      continue;
    }
    if (n < 0 && errno == EINTR) continue;
    break;
  }
#endif
  if (filled < len) {
    const int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) {
      throw std::runtime_error("unable to open /dev/urandom");
    }
    while (filled < len) {
      const ssize_t n = ::read(fd, out + filled, len - filled);
      if (n > 0) {
        filled += static_cast<std::size_t>(n);
      } else if (n < 0 && errno == EINTR) {
        continue;
      } else {
        ::close(fd);
        throw std::runtime_error("failed reading from /dev/urandom");
      }
    }
    ::close(fd);
  }
#endif
}

} // namespace onesay::control
