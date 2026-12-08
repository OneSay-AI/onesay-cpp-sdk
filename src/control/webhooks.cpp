#include "onesay/control/webhooks.hpp"

#include <chrono>
#include <cstdint>
#include <limits>
#include <vector>

#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_spec.hpp"
#include "onesay/control/json.hpp"

namespace onesay::control {

namespace {

std::vector<std::uint8_t> decode_webhook_secret(std::string_view raw) {
  const std::string_view trimmed = trim_whitespace(raw);
  if (trimmed.empty()) {
    throw OneSayError::invalid_input(
        "webhook signing secret must not be empty",
        generated::ErrorCode::MessageInvalid);
  }
  if (trimmed.size() >= kWebhookSecretPrefix.size()
      && trimmed.substr(0, kWebhookSecretPrefix.size()) == kWebhookSecretPrefix) {
    const std::string_view b64 = trimmed.substr(kWebhookSecretPrefix.size());
    if (b64.empty()) {
      throw OneSayError::invalid_input(
          "webhook signing secret after whsec_ prefix is empty",
          generated::ErrorCode::MessageInvalid);
    }
    // Strict Base64 decoding (never falls back to plaintext on malformed Base64).
    const auto decoded = base64_decode(b64, true);
    if (!decoded.has_value() || decoded->empty()) {
      throw OneSayError::invalid_input(
          "webhook signing secret after whsec_ prefix is not valid base64",
          generated::ErrorCode::MessageInvalid);
    }
    return *decoded;
  }
  return std::vector<std::uint8_t>(trimmed.begin(), trimmed.end());
}

std::array<std::uint8_t, kSha256DigestSize> compute_webhook_mac(
    const std::vector<std::uint8_t>& key,
    std::string_view webhook_id,
    std::string_view webhook_timestamp,
    std::string_view raw_payload) {
  std::string signed_input;
  signed_input.reserve(webhook_id.size() + 1u + webhook_timestamp.size() + 1u + raw_payload.size());
  signed_input.append(webhook_id.data(), webhook_id.size());
  signed_input.push_back('.');
  signed_input.append(webhook_timestamp.data(), webhook_timestamp.size());
  signed_input.push_back('.');
  signed_input.append(raw_payload.data(), raw_payload.size());
  return hmac_sha256(key, signed_input);
}

bool parse_positive_int64(std::string_view raw, std::int64_t& out) noexcept {
  if (raw.empty() || raw.size() > 19u) return false;
  if (raw[0] < '1' || raw[0] > '9') return false;
  std::uint64_t acc = 0u;
  constexpr std::uint64_t kMax = static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
  for (char ch : raw) {
    if (ch < '0' || ch > '9') return false;
    const auto d = static_cast<std::uint64_t>(ch - '0');
    if (acc > (kMax - d) / 10u) return false;
    acc = acc * 10u + d;
  }
  if (acc == 0u) return false;
  out = static_cast<std::int64_t>(acc);
  return true;
}

std::optional<std::string_view> lookup_header_icase(
    const std::map<std::string, std::string>& headers,
    std::string_view target_lower) noexcept {
  for (const auto& kv : headers) {
    if (kv.first.size() != target_lower.size()) continue;
    bool match = true;
    for (std::size_t i = 0; i < target_lower.size(); ++i) {
      char a = kv.first[i];
      if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
      if (a != target_lower[i]) {
        match = false;
        break;
      }
    }
    if (match) {
      return std::string_view(kv.second);
    }
  }
  return std::nullopt;
}

struct ScopedKeyListZeroizer {
  std::vector<std::vector<std::uint8_t>>& keys;
  ~ScopedKeyListZeroizer() {
    for (auto& k : keys) {
      secure_zeroize(k);
    }
  }
};

} // namespace

std::string sign_webhook_payload(
    std::string_view secret,
    std::string_view webhook_id,
    std::int64_t timestamp_unix_secs,
    std::string_view raw_payload) {
  const std::string_view id = trim_whitespace(webhook_id);
  if (id.empty()) {
    throw OneSayError::invalid_input("webhook-id must not be empty");
  }
  if (timestamp_unix_secs <= 0) {
    throw OneSayError::invalid_input("webhook timestamp must be a positive Unix timestamp in seconds");
  }
  std::vector<std::uint8_t> key = decode_webhook_secret(secret);
  const auto mac = compute_webhook_mac(key, id, std::to_string(timestamp_unix_secs), raw_payload);
  secure_zeroize(key);
  return "v1," + base64_encode(mac.data(), mac.size());
}

void verify_webhook_signature(
    std::string_view raw_payload,
    std::string_view webhook_id,
    std::string_view webhook_timestamp,
    std::string_view signature_header,
    std::string_view secret,
    WebhookVerifyOptions options) {
  verify_webhook_signature_multi(
      raw_payload,
      webhook_id,
      webhook_timestamp,
      signature_header,
      std::vector<std::string>{std::string(secret)},
      options);
}

void verify_webhook_signature_multi(
    std::string_view raw_payload,
    std::string_view webhook_id,
    std::string_view webhook_timestamp,
    std::string_view signature_header,
    const std::vector<std::string>& secrets,
    WebhookVerifyOptions options) {
  const std::string_view id = trim_whitespace(webhook_id);
  const std::string_view ts_raw = trim_whitespace(webhook_timestamp);
  const std::string_view sig_header = trim_whitespace(signature_header);

  if (id.empty()) {
    throw OneSayError::invalid_input("missing webhook-id header", generated::ErrorCode::MessageInvalid);
  }
  if (ts_raw.empty()) {
    throw OneSayError::invalid_input("missing webhook-timestamp header", generated::ErrorCode::MessageInvalid);
  }
  if (sig_header.empty()) {
    throw OneSayError::invalid_input("missing webhook-signature header", generated::ErrorCode::MessageInvalid);
  }
  if (secrets.empty()) {
    throw OneSayError::invalid_input("at least one webhook signing secret is required", generated::ErrorCode::MessageInvalid);
  }

  std::int64_t ts_secs = 0;
  if (!parse_positive_int64(ts_raw, ts_secs)) {
    throw OneSayError::invalid_input(
        "webhook-timestamp must be a positive Unix timestamp in seconds",
        generated::ErrorCode::MessageInvalid);
  }

  if (!options.disable_timestamp_check) {
    const std::int64_t tolerance = options.tolerance_secs > 0
        ? options.tolerance_secs
        : kDefaultWebhookToleranceSecs;
    std::int64_t ref_secs = 0;
    if (options.now_unix_secs.has_value()) {
      ref_secs = *options.now_unix_secs;
    } else {
      const auto now_tp = std::chrono::system_clock::now();
      ref_secs = std::chrono::duration_cast<std::chrono::seconds>(now_tp.time_since_epoch()).count();
    }
    const std::int64_t delta = ref_secs >= ts_secs ? (ref_secs - ts_secs) : (ts_secs - ref_secs);
    if (delta > tolerance) {
      throw OneSayError(
          generated::ErrorCode::TokenExpired,
          "token_expired",
          0,
          "sdk.webhook_timestamp_out_of_range",
          "webhook timestamp skew (" + std::to_string(delta) + "s) exceeds allowed tolerance (" + std::to_string(tolerance) + "s)",
          {},
          std::nullopt,
          std::nullopt,
          false);
    }
  }

  std::vector<std::vector<std::uint8_t>> decoded_keys;
  decoded_keys.reserve(secrets.size());
  ScopedKeyListZeroizer guard{decoded_keys};
  for (const auto& s : secrets) {
    decoded_keys.push_back(decode_webhook_secret(s));
  }

  std::vector<std::array<std::uint8_t, kSha256DigestSize>> expected_macs;
  expected_macs.reserve(decoded_keys.size());
  for (const auto& key : decoded_keys) {
    expected_macs.push_back(compute_webhook_mac(key, id, ts_raw, raw_payload));
  }

  // Split signature_header by ASCII whitespace.
  bool valid_version_found = false;
  std::size_t pos = 0u;
  while (pos < sig_header.size()) {
    while (pos < sig_header.size() && (sig_header[pos] == ' ' || sig_header[pos] == '\t' || sig_header[pos] == '\r' || sig_header[pos] == '\n')) {
      ++pos;
    }
    if (pos >= sig_header.size()) break;
    std::size_t end = pos;
    while (end < sig_header.size() && sig_header[end] != ' ' && sig_header[end] != '\t' && sig_header[end] != '\r' && sig_header[end] != '\n') {
      ++end;
    }
    const std::string_view entry = sig_header.substr(pos, end - pos);
    pos = end;

    const std::size_t comma = entry.find(',');
    if (comma == std::string_view::npos) continue;
    const std::string_view version = entry.substr(0, comma);
    const std::string_view b64_sig = entry.substr(comma + 1u);
    if (version != "v1" || b64_sig.empty()) continue;
    valid_version_found = true;

    const auto received = base64_decode(b64_sig, false);
    if (!received.has_value()) continue;
    for (const auto& expected : expected_macs) {
      if (constant_time_equal(received->data(), received->size(), expected.data(), expected.size())) {
        return;
      }
    }
  }

  if (!valid_version_found) {
    throw OneSayError(
        generated::ErrorCode::MessageInvalid,
        "message_invalid",
        0,
        "sdk.webhook_signature_invalid",
        "webhook-signature header contains no v1 signatures",
        {},
        std::nullopt,
        std::nullopt,
        false);
  }

  throw OneSayError(
      generated::ErrorCode::TokenInvalid,
      "token_invalid",
      0,
      "sdk.webhook_signature_invalid",
      "webhook HMAC-SHA256 signature verification failed",
      {},
      std::nullopt,
      std::nullopt,
      false);
}

bool verify_webhook_headers(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    const std::vector<std::string>& secrets,
    WebhookVerifyOptions options) noexcept {
  try {
    const auto id = lookup_header_icase(headers, kWebhookIdHeader);
    const auto ts = lookup_header_icase(headers, kWebhookTimestampHeader);
    const auto sig = lookup_header_icase(headers, kWebhookSignatureHeader);
    if (!id.has_value() || !ts.has_value() || !sig.has_value()) {
      return false;
    }
    verify_webhook_signature_multi(raw_payload, *id, *ts, *sig, secrets, options);
    return true;
  } catch (...) {
    return false;
  }
}

bool verify_webhook_headers(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    std::string_view secret,
    WebhookVerifyOptions options) noexcept {
  try {
    return verify_webhook_headers(
        headers,
        raw_payload,
        std::vector<std::string>{std::string(secret)},
        options);
  } catch (...) {
    return false;
  }
}

WebhookEvent parse_webhook_event(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    const std::vector<std::string>& secrets,
    WebhookVerifyOptions options) {
  const auto id = lookup_header_icase(headers, kWebhookIdHeader);
  const auto ts = lookup_header_icase(headers, kWebhookTimestampHeader);
  const auto sig = lookup_header_icase(headers, kWebhookSignatureHeader);
  verify_webhook_signature_multi(
      raw_payload,
      id.value_or(std::string_view{}),
      ts.value_or(std::string_view{}),
      sig.value_or(std::string_view{}),
      secrets,
      options);

  const auto parsed = parse_json(raw_payload);
  const auto* obj_box = std::get_if<generated::JsonObjectBox>(&parsed.value);
  if (!obj_box) {
    throw OneSayError::response_invalid("webhook event payload must be a JSON object");
  }
  const auto& obj = obj_box->get();

  const auto get_str = [&](const std::string& key) -> std::string {
    const auto it = obj.find(key);
    if (it == obj.end()) return {};
    if (const auto* s = std::get_if<std::string>(&it->second.value)) return *s;
    return {};
  };

  WebhookEvent evt;
  evt.event_id = get_str("event_id");
  evt.event_type = get_str("event_type");
  if (evt.event_id.empty() || evt.event_type.empty()) {
    throw OneSayError::response_invalid("webhook event payload is missing event_id or event_type");
  }
  evt.schema_version = get_str("schema_version");
  evt.idempotency_key = get_str("idempotency_key");
  evt.occurred_at = get_str("occurred_at");
  evt.environment_id = get_str("environment_id");
  evt.room_id = get_str("room_id");
  evt.agent_execution_id = get_str("agent_execution_id");
  if (const auto it = obj.find("agent_call_link_id"); it != obj.end()) {
    if (const auto* s = std::get_if<std::string>(&it->second.value)) {
      evt.agent_call_link_id = *s;
    }
  }
  if (const auto it = obj.find("seq"); it != obj.end()) {
    if (const auto* iv = std::get_if<std::int64_t>(&it->second.value)) {
      evt.seq = *iv;
    }
  }
  if (const auto it = obj.find("external_ids"); it != obj.end()) {
    if (const auto* m = std::get_if<generated::JsonObjectBox>(&it->second.value)) {
      for (const auto& kv : m->get()) {
        if (const auto* s = std::get_if<std::string>(&kv.second.value)) {
          evt.external_ids[kv.first] = *s;
        }
      }
    }
  }
  if (const auto it = obj.find("data"); it != obj.end()) {
    evt.data = it->second;
  }
  return evt;
}

WebhookEvent parse_webhook_event(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    std::string_view secret,
    WebhookVerifyOptions options) {
  return parse_webhook_event(
      headers,
      raw_payload,
      std::vector<std::string>{std::string(secret)},
      options);
}

} // namespace onesay::control
