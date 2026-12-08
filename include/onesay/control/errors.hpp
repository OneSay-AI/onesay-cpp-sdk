#pragma once
#ifndef ONESAY_CONTROL_ERRORS_HPP
#define ONESAY_CONTROL_ERRORS_HPP

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "onesay/control/generated/generated_models.hpp"
#include "onesay/control/generated/generated_spec.hpp"

namespace onesay::control {

class OneSayError : public std::runtime_error {
 public:
  OneSayError(
      std::optional<generated::ErrorCode> code,
      std::string raw_code,
      int status,
      std::string type,
      std::string message,
      std::string request_id = {},
      std::optional<int> retry_after_ms = std::nullopt,
      std::optional<generated::JsonObject> details = std::nullopt,
      bool retryable = false);

  std::optional<generated::ErrorCode> code() const noexcept { return code_; }
  const std::string& raw_code() const noexcept { return raw_code_; }
  int status() const noexcept { return status_; }
  const std::string& type() const noexcept { return type_; }
  const std::string& message() const noexcept { return message_; }
  const std::string& request_id() const noexcept { return request_id_; }
  std::optional<int> retry_after_ms() const noexcept { return retry_after_ms_; }
  const std::optional<generated::JsonObject>& details() const noexcept { return details_; }
  bool retryable() const noexcept { return retryable_; }

  static OneSayError invalid_input(
      std::string message,
      generated::ErrorCode code = generated::ErrorCode::MessageInvalid);

  static OneSayError response_invalid(
      std::string message,
      int status = 0,
      std::string request_id = {},
      std::string type = "sdk.response_invalid");

  static OneSayError forbidden_server_credential();

  static OneSayError network(std::string message, bool retryable = true);

  static OneSayError response_too_large(
      std::size_t limit_bytes,
      int status = 0,
      std::string request_id = {});

  static OneSayError redirect_refused(int status, std::string request_id = {});

  static OneSayError cancelled(std::string message = "request was cancelled");

 private:
  static std::string format_what(
      const std::string& raw_code,
      const std::string& message,
      int status,
      const std::string& request_id,
      std::optional<int> retry_after_ms);

  std::optional<generated::ErrorCode> code_{std::nullopt};
  std::string raw_code_{};
  int status_{0};
  std::string type_{};
  std::string message_{};
  std::string request_id_{};
  std::optional<int> retry_after_ms_{std::nullopt};
  std::optional<generated::JsonObject> details_{std::nullopt};
  bool retryable_{false};
};

// Returns true if raw carries a server-only osp_* API key prefix after trimming outer
// whitespace and repeatedly stripping case-insensitive leading "Bearer " prefixes.
bool is_forbidden_server_api_key(std::string_view raw) noexcept;

// Validates a short-lived user, app, or device bearer token for ControlClient.
// Rejects empty values, ASCII control characters, osp_* keys (including case and
// "Bearer " prefix variants), and any internal whitespace.
std::string validate_client_bearer_token(std::string_view raw);

// Validates a backend credential for ServerClient (explicitly permitting osp_* keys).
// Rejects empty values, ASCII control characters, and internal whitespace.
std::string validate_server_credential(std::string_view raw);

// Decodes a canonical OneSayErrorEnvelope from HTTP error response bytes, falling back
// to structured HTTP 429 rate-limit, 5xx transient, or non-envelope errors.
OneSayError decode_api_error(
    std::string_view body,
    int status,
    std::string_view header_request_id = {},
    std::optional<int> retry_after_ms = std::nullopt);

// Parses an RFC 9110 Retry-After header (delta-seconds or IMF-fixdate) into bounded milliseconds.
std::optional<int> parse_retry_after_ms(
    std::string_view header_value,
    std::int64_t now_unix_secs);

bool has_ascii_control(std::string_view value) noexcept;
bool has_any_whitespace(std::string_view value) noexcept;
std::string_view trim_whitespace(std::string_view value) noexcept;

} // namespace onesay::control

#endif // ONESAY_CONTROL_ERRORS_HPP
