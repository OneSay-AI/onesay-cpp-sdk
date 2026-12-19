#include "onesay/onesay.hpp"
#include "test_framework.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace onesay::control;

std::vector<std::uint8_t> hex_to_bytes(std::string_view hex) {
  std::vector<std::uint8_t> out;
  out.reserve(hex.size() / 2u);
  auto nib = [](char c) -> std::uint8_t {
    if (c >= '0' && c <= '9') return static_cast<std::uint8_t>(c - '0');
    if (c >= 'a' && c <= 'f') return static_cast<std::uint8_t>(10 + (c - 'a'));
    return static_cast<std::uint8_t>(10 + (c - 'A'));
  };
  for (std::size_t i = 0; i + 1u < hex.size(); i += 2u) {
    out.push_back(static_cast<std::uint8_t>((nib(hex[i]) << 4) | nib(hex[i + 1u])));
  }
  return out;
}

ONESAY_TEST("crypto_sha256_hmac_hkdf_and_zeroize") {
  // FIPS 180-4 SHA-256 vectors.
  ONESAY_CHECK_EQ(
      sha256_hex(""),
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  ONESAY_CHECK_EQ(
      sha256_hex("abc"),
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  ONESAY_CHECK_EQ(
      sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
      "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

  // RFC 4231 HMAC-SHA256 Test Case 1 & 2 & 6 (key > 64 bytes).
  {
    const std::vector<std::uint8_t> key(20u, 0x0bu);
    const auto mac = hmac_sha256(key, "Hi There");
    ONESAY_CHECK_EQ(
        to_hex_lower(mac.data(), mac.size()),
        "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
  }
  {
    const std::string key_str = "Jefe";
    const std::vector<std::uint8_t> key(key_str.begin(), key_str.end());
    const auto mac = hmac_sha256(key, "what do ya want for nothing?");
    ONESAY_CHECK_EQ(
        to_hex_lower(mac.data(), mac.size()),
        "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  }
  {
    const std::vector<std::uint8_t> key(131u, 0xaau);
    const auto mac = hmac_sha256(key, "Test Using Larger Than Block-Size Key - Hash Key First");
    ONESAY_CHECK_EQ(
        to_hex_lower(mac.data(), mac.size()),
        "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
  }

  // RFC 5869 HKDF-SHA256 Test Case 1 & 3 (zero-length salt and info).
  {
    const auto ikm = hex_to_bytes("0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b");
    const auto salt = hex_to_bytes("000102030405060708090a0b0c");
    const auto info = hex_to_bytes("f0f1f2f3f4f5f6f7f8f9");
    const auto okm = hkdf_sha256(ikm, salt, info, 42u);
    ONESAY_CHECK_EQ(
        to_hex_lower(okm.data(), okm.size()),
        "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
  }
  {
    const auto ikm = hex_to_bytes("0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b0b");
    const auto okm = hkdf_sha256(ikm, {}, {}, 42u);
    ONESAY_CHECK_EQ(
        to_hex_lower(okm.data(), okm.size()),
        "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d9d201395faa4b61a96c8");
  }
  ONESAY_CHECK_THROWS(hkdf_sha256({}, {}, {}, 32u), std::invalid_argument);
  ONESAY_CHECK_THROWS(hkdf_sha256({1u}, {}, {}, 0u), std::invalid_argument);
  ONESAY_CHECK_THROWS(hkdf_sha256({1u}, {}, {}, 255u * 32u + 1u), std::invalid_argument);

  // Constant-time comparison.
  ONESAY_CHECK(constant_time_equal("abcdef", "abcdef"));
  ONESAY_CHECK(!constant_time_equal("abcdef", "abcdeg"));
  ONESAY_CHECK(!constant_time_equal("abc", "abcd"));

  // Secure zeroization overwrites raw bytes via volatile write.
  std::array<std::uint8_t, 16> raw_buf{};
  raw_buf.fill(0x5au);
  secure_zeroize(raw_buf.data(), raw_buf.size());
  for (std::uint8_t b : raw_buf) {
    ONESAY_CHECK_EQ(static_cast<int>(b), 0);
  }
  std::string secret = "sensitive-bytes-to-wipe";
  secure_zeroize(secret);
  ONESAY_CHECK(secret.empty());

  // Strict Base64 & Base64URL checks.
  const std::vector<std::uint8_t> sample = {'f', 'o', 'o', 'b', 'a', 'r'};
  ONESAY_CHECK_EQ(base64_encode(sample), "Zm9vYmFy");
  const auto dec = base64_decode("Zm9vYmFy");
  ONESAY_CHECK(dec.has_value());
  ONESAY_CHECK(*dec == sample);
  ONESAY_CHECK(!base64_decode("not!valid!base64").has_value());
  ONESAY_CHECK(!base64_decode("AB==").has_value()); // non-zero trailing pad bits rejected!
  ONESAY_CHECK(!base64_decode("Zm9vYmF", true).has_value()); // non-zero trailing pad bits rejected unpadded!
  ONESAY_CHECK(!base64_decode("Zm9vYmE").has_value()); // unpadded rejected when allow_unpadded=false
  const auto unpadded_ok = base64_decode("Zm9vYmE", true);
  ONESAY_CHECK(unpadded_ok.has_value());
  ONESAY_CHECK_EQ(std::string(unpadded_ok->begin(), unpadded_ok->end()), std::string("fooba"));

  // SHA-256 block padding boundary lengths (55, 56, 63, 64, 65 bytes; independent FIPS 180-4 vectors).
  ONESAY_CHECK_EQ(sha256_hex(std::string(55u, 'a')),
                  std::string("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"));
  ONESAY_CHECK_EQ(sha256_hex(std::string(56u, 'a')),
                  std::string("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"));
  ONESAY_CHECK_EQ(sha256_hex(std::string(63u, 'a')),
                  std::string("7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"));
  ONESAY_CHECK_EQ(sha256_hex(std::string(64u, 'a')),
                  std::string("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"));
  ONESAY_CHECK_EQ(sha256_hex(std::string(65u, 'a')),
                  std::string("635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"));

  // Long HMAC-SHA256 key (> 64 bytes) hashing & zeroization path.
  const std::vector<std::uint8_t> long_key(72u, 0xaau);
  const auto long_mac = hmac_sha256(long_key, "Test long key");
  ONESAY_CHECK_EQ(to_hex_lower(long_mac.data(), long_mac.size()),
                  std::string("92e8b78179510c2889c02ec05e90c7880a79cf5411999e7144bae1d13e98ba20"));
}

// E2EE frame-key parity with the JavaScript SDK. The vectors are copied verbatim from the platform fixture
// tests/fixtures/sdk-e2ee/frame-key-vectors.json (livekit-client 2.22.3's raw-key HKDF import). The Quickstart's
// client-sdk-cpp KeyProviderOptions select KeyDerivationFunction::HKDF with LiveKit's default ratchet salt, and
// LiveKit's frame cryptor then derives each frame key as HKDF-SHA256(media key, salt "LKFrameEncryptionKey",
// info = 128 zero bytes, 16 bytes). Rows are positional, one value per line: name, media key, HKDF frame key,
// PBKDF2 frame key (LiveKit's native default, which must not be selected).
ONESAY_TEST("e2ee_frame_keys_match_javascript_sdk") {
  const std::array<std::array<std::string_view, 4>, 3> vectors{{
      {"sequential",
       "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f",
       "6d0dd7b3d6f4efde47ab9a9e15abde76",
       "74884f8739e616fffc831a2172ff98b7"},
      {"sha256-label",
       "4925563fdc162e13690c217ff94b87ddfa261a0716c9b7ed37a6ea6a350294a8",
       "3c63a03c19da78481d816f118bbbe4da",
       "c9b2c12189de86f12246372ef3f6e4fe"},
      {"all-0xa5",
       "a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5",
       "6b79822b72e501e8adbf38db5fe33ee8",
       "8efdadf64c1f6eec0192c0df70382d7a"},
  }};
  const std::string_view salt_text = "LKFrameEncryptionKey";
  const std::vector<std::uint8_t> salt(salt_text.begin(), salt_text.end());
  const std::vector<std::uint8_t> info(128u, 0u);
  for (const auto& vector : vectors) {
    const auto media_key = hex_to_bytes(vector[1]);
    ONESAY_CHECK_EQ(media_key.size(), static_cast<std::size_t>(32u));
    const auto frame_key = hkdf_sha256(media_key, salt, info, 16u);
    const std::string derived = to_hex_lower(frame_key.data(), frame_key.size());
    ONESAY_CHECK_EQ(derived, std::string(vector[2]));
    ONESAY_CHECK(derived != std::string(vector[3]));
  }
}

ONESAY_TEST("json_rfc8259_edge_cases") {
  // Valid surrogate pair decoding (\uD83D\uDE00 -> UTF-8 F0 9F 98 80).
  const auto emoji = parse_json("\"\\ud83d\\ude00\"");
  const auto* emoji_str = std::get_if<std::string>(&emoji.value);
  ONESAY_CHECK(emoji_str != nullptr);
  ONESAY_CHECK_EQ(emoji_str->size(), 4u);
  ONESAY_CHECK_EQ(static_cast<unsigned char>((*emoji_str)[0]), 0xf0u);
  ONESAY_CHECK_EQ(static_cast<unsigned char>((*emoji_str)[1]), 0x9fu);
  ONESAY_CHECK_EQ(static_cast<unsigned char>((*emoji_str)[2]), 0x98u);
  ONESAY_CHECK_EQ(static_cast<unsigned char>((*emoji_str)[3]), 0x80u);

  // Hostile JSON inputs strictly rejected.
  ONESAY_CHECK_THROWS(parse_json("\"\\ud800\""), OneSayError);             // unpaired high surrogate
  ONESAY_CHECK_THROWS(parse_json("\"\\udc00\""), OneSayError);             // unpaired low surrogate
  ONESAY_CHECK_THROWS(parse_json("\"\\u000g\""), OneSayError);             // invalid hex
  ONESAY_CHECK_THROWS(parse_json("01"), OneSayError);                      // leading zero
  ONESAY_CHECK_THROWS(parse_json("+1"), OneSayError);                      // leading plus
  ONESAY_CHECK_THROWS(parse_json("{\"a\":1} trailing"), OneSayError);      // trailing garbage
  ONESAY_CHECK_THROWS(parse_json(std::string("\"\x01\"")), OneSayError);   // unescaped control char
  ONESAY_CHECK_THROWS(parse_json(std::string("\"\xff\"")), OneSayError);   // invalid UTF-8

  // Depth limit: 64 nested arrays allowed, 65 rejected.
  const std::string ok_depth = std::string(64u, '[') + std::string(64u, ']');
  const std::string bad_depth = std::string(65u, '[') + std::string(65u, ']');
  (void)parse_json(ok_depth);
  ONESAY_CHECK_THROWS(parse_json(bad_depth), OneSayError);

  // -0 rejected in strict Consent canonical JSON, allowed when relaxed.
  ONESAY_CHECK_THROWS(canonical_json_from_str("-0"), OneSayError);
  ONESAY_CHECK_EQ(canonical_json_from_str("-0", CanonicalOptions{true}), "0");

  // Non-standard numbers (NaN/Infinity), truncated UTF-8 sequences, and 64-bit integer overflow.
  ONESAY_CHECK_THROWS(parse_json("NaN"), OneSayError);
  ONESAY_CHECK_THROWS(parse_json("Infinity"), OneSayError);
  ONESAY_CHECK_THROWS(parse_json("-Infinity"), OneSayError);
  ONESAY_CHECK_THROWS(parse_json(std::string("\"\xE2\x80\"")), OneSayError); // truncated 3-byte UTF-8
  ONESAY_CHECK_THROWS(parse_json(std::string("\"\xF0\x9F\x98\"")), OneSayError); // truncated 4-byte UTF-8
  ONESAY_CHECK_THROWS(canonical_json_from_str("999999999999999999999999999999"), OneSayError);
  ONESAY_CHECK_THROWS(canonical_json(generated::JsonValue(std::numeric_limits<double>::quiet_NaN()), CanonicalOptions{true}), OneSayError);
  ONESAY_CHECK_THROWS(canonical_json(generated::JsonValue(std::numeric_limits<double>::infinity()), CanonicalOptions{true}), OneSayError);
}

} // namespace
