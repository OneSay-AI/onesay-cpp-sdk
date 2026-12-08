#pragma once
#ifndef ONESAY_CONTROL_TRANSPORT_HPP
#define ONESAY_CONTROL_TRANSPORT_HPP

#include <atomic>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace onesay::control {

inline constexpr std::size_t kControlMaxResponseBytes = 1024u * 1024u; // 1 MiB
inline constexpr std::size_t kRtcMaxResponseBytes = 64u * 1024u;       // 64 KiB
inline constexpr int kDefaultHttpTimeoutMs = 15000;
inline constexpr int kMaxHttpTimeoutMs = 120000;

struct HttpRequest {
  std::string method{"GET"};
  std::string url{};
  std::vector<std::pair<std::string, std::string>> headers{};
  std::string body{};
  int timeout_ms{kDefaultHttpTimeoutMs};
  std::size_t max_response_bytes{kControlMaxResponseBytes};
  std::shared_ptr<std::atomic<bool>> cancel_flag{};

  std::optional<std::string_view> find_header(std::string_view name) const noexcept;
};

struct HttpResponse {
  int status_code{0};
  std::vector<std::pair<std::string, std::string>> headers{};
  std::string body{};

  std::optional<std::string_view> find_header(std::string_view name) const noexcept;
};

// Abstract pluggable HTTP transport interface.
// Implementations must enforce http/https-only schemes, refuse 3xx redirects,
// respect cancel_flag, and bound response body reads to max_response_bytes.
class HttpTransport {
 public:
  virtual ~HttpTransport() = default;
  virtual HttpResponse send(const HttpRequest& request) = 0;
};

// Cross-platform zero-external-dependency TCP HTTP/1.1 loopback transport (WinSock2 / POSIX sockets).
// Supports real loopback http:// (localhost, 127.0.0.1, [::1]) with streaming byte caps,
// chunked transfer decoding, cooperative cancellation, and strict 3xx redirect refusal.
// For production https:// endpoints, compile with -DONESAY_ENABLE_CURL=ON (CurlHttpTransport)
// or inject a custom HttpTransport implementation.
class LoopbackHttpTransport final : public HttpTransport {
 public:
  HttpResponse send(const HttpRequest& request) override;
};

#ifdef ONESAY_ENABLE_CURL
// Optional production HTTPS/TLS 1.2+ transport adapter backed by libcurl.
// Enabled via CMake option -DONESAY_ENABLE_CURL=ON.
class CurlHttpTransport final : public HttpTransport {
 public:
  CurlHttpTransport() = default;
  HttpResponse send(const HttpRequest& request) override;
};
#endif

// Creates the default HttpTransport (CurlHttpTransport when ONESAY_ENABLE_CURL is defined,
// otherwise LoopbackHttpTransport).
std::shared_ptr<HttpTransport> create_default_transport();

} // namespace onesay::control

#endif // ONESAY_CONTROL_TRANSPORT_HPP
