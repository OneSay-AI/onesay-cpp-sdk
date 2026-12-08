#pragma once
#ifndef ONESAY_CONTROL_WEBHOOKS_HPP
#define ONESAY_CONTROL_WEBHOOKS_HPP

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "onesay/control/generated/generated_models.hpp"

namespace onesay::control {

inline constexpr std::string_view kWebhookIdHeader = "webhook-id";
inline constexpr std::string_view kWebhookTimestampHeader = "webhook-timestamp";
inline constexpr std::string_view kWebhookSignatureHeader = "webhook-signature";
inline constexpr std::string_view kWebhookSecretPrefix = "whsec_";
inline constexpr std::int64_t kDefaultWebhookToleranceSecs = 300;

struct WebhookVerifyOptions {
  // Maximum permitted absolute skew in seconds between webhook-timestamp and now.
  // Defaults to kDefaultWebhookToleranceSecs (300s) when <= 0.
  std::int64_t tolerance_secs{kDefaultWebhookToleranceSecs};
  // When true, skips replay window enforcement while still requiring a valid positive
  // integer timestamp in the HMAC signing input.
  bool disable_timestamp_check{false};
  // Injectable reference Unix timestamp (seconds) for deterministic replay testing.
  // Used solely for webhook anti-replay verification, never for RTC/JWT checks.
  std::optional<std::int64_t> now_unix_secs{std::nullopt};
};

struct WebhookEvent {
  std::string event_id{};
  std::string event_type{};
  std::string schema_version{};
  std::string idempotency_key{};
  std::string occurred_at{};
  std::string environment_id{};
  std::string room_id{};
  std::string agent_execution_id{};
  std::optional<std::string> agent_call_link_id{std::nullopt};
  std::int64_t seq{0};
  std::map<std::string, std::string> external_ids{};
  generated::JsonValue data{nullptr};
};

// Signs a Standard Webhooks v1 HMAC-SHA256 header ("v1,<base64>") over "<webhook_id>.<timestamp>.<payload>".
// Throws OneSayError on empty webhook_id, timestamp <= 0, or invalid secret.
std::string sign_webhook_payload(
    std::string_view secret,
    std::string_view webhook_id,
    std::int64_t timestamp_unix_secs,
    std::string_view raw_payload);

// Verifies an inbound Standard Webhooks delivery using constant-time HMAC-SHA256 comparison
// against a single signing secret. Throws OneSayError on failure.
void verify_webhook_signature(
    std::string_view raw_payload,
    std::string_view webhook_id,
    std::string_view webhook_timestamp,
    std::string_view signature_header,
    std::string_view secret,
    WebhookVerifyOptions options = {});

// Verifies an inbound Standard Webhooks delivery against one or more active signing secrets
// (supporting zero-downtime key rotation). Throws OneSayError on failure.
void verify_webhook_signature_multi(
    std::string_view raw_payload,
    std::string_view webhook_id,
    std::string_view webhook_timestamp,
    std::string_view signature_header,
    const std::vector<std::string>& secrets,
    WebhookVerifyOptions options = {});

// Case-insensitively extracts Standard Webhooks headers (failing closed on missing or empty headers)
// and verifies raw_payload. Returns true iff verification succeeds.
bool verify_webhook_headers(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    const std::vector<std::string>& secrets,
    WebhookVerifyOptions options = {}) noexcept;

bool verify_webhook_headers(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    std::string_view secret,
    WebhookVerifyOptions options = {}) noexcept;

// Verifies headers + signature over raw_payload (throwing OneSayError on failure) and decodes WebhookEvent.
WebhookEvent parse_webhook_event(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    const std::vector<std::string>& secrets,
    WebhookVerifyOptions options = {});

WebhookEvent parse_webhook_event(
    const std::map<std::string, std::string>& headers,
    std::string_view raw_payload,
    std::string_view secret,
    WebhookVerifyOptions options = {});

} // namespace onesay::control

#endif // ONESAY_CONTROL_WEBHOOKS_HPP
