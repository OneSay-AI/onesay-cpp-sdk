#include "onesay/control/transport.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_spec.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef ONESAY_ENABLE_CURL
#include <curl/curl.h>
#endif

namespace onesay::control {

namespace {

inline constexpr std::size_t kMaxResponseHeaderBytes = 64u * 1024u;

bool equals_icase(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    char ca = a[i];
    char cb = b[i];
    if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
    if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
    if (ca != cb) return false;
  }
  return true;
}

struct ParsedHttpUrl {
  std::string scheme{};
  std::string host{};
  std::string host_header{};
  std::uint16_t port{80};
  std::string target{"/"};
  bool is_loopback{false};
};

ParsedHttpUrl parse_and_validate_http_url(std::string_view raw_url) {
  const std::string_view trimmed = trim_whitespace(raw_url);
  if (trimmed.empty() || has_ascii_control(trimmed) || has_any_whitespace(trimmed)) {
    throw OneSayError::invalid_input("HTTP request URL is empty or contains invalid characters");
  }
  if (trimmed.find('#') != std::string_view::npos || trimmed.find('\\') != std::string_view::npos) {
    throw OneSayError::invalid_input("HTTP request URL must not contain fragments or backslashes");
  }
  const std::size_t scheme_sep = trimmed.find("://");
  if (scheme_sep == std::string_view::npos || scheme_sep == 0u) {
    throw OneSayError::invalid_input("HTTP request URL is missing scheme");
  }
  const std::string scheme = generated::detail::to_ascii_lower(trimmed.substr(0, scheme_sep));
  if (scheme != "http" && scheme != "https") {
    throw OneSayError::invalid_input("HTTP transport permits only 'http' and 'https' URL schemes");
  }
  const std::string_view rest = trimmed.substr(scheme_sep + 3u);
  const std::size_t slash = rest.find('/');
  const std::size_t qmark = rest.find('?');
  std::size_t auth_end = rest.size();
  if (slash != std::string_view::npos && slash < auth_end) auth_end = slash;
  if (qmark != std::string_view::npos && qmark < auth_end) auth_end = qmark;

  const std::string_view authority = rest.substr(0, auth_end);
  const std::string_view tail = rest.substr(auth_end);
  if (authority.empty()) {
    throw OneSayError::invalid_input("HTTP request URL is missing hostname");
  }
  if (authority.find('@') != std::string_view::npos) {
    throw OneSayError::invalid_input("HTTP request URL must not contain embedded credentials");
  }

  ParsedHttpUrl out;
  out.scheme = scheme;
  out.port = (scheme == "https") ? 443u : 80u;
  bool ipv6_loopback = false;
  if (authority.front() == '[') {
    const std::size_t close = authority.find(']');
    if (close == std::string_view::npos || close <= 1u) {
      throw OneSayError::invalid_input("HTTP request URL has malformed IPv6 host");
    }
    const std::string_view inner = authority.substr(1u, close - 1u);
    if (!generated::detail::parse_ipv6_literal(inner, ipv6_loopback)) {
      throw OneSayError::invalid_input("HTTP request URL has invalid IPv6 host");
    }
    out.host = ipv6_loopback ? "::1" : generated::detail::to_ascii_lower(inner);
    const std::string_view trailing = authority.substr(close + 1u);
    if (!trailing.empty()) {
      if (trailing.front() != ':') {
        throw OneSayError::invalid_input("HTTP request URL has malformed port");
      }
      try {
        out.port = generated::detail::parse_port(trailing.substr(1u));
      } catch (const std::invalid_argument&) {
        throw OneSayError::invalid_input("HTTP request URL has invalid port");
      }
    }
    out.host_header = "[" + out.host + "]";
  } else {
    const std::size_t colon = authority.find(':');
    std::string_view host_part = authority;
    if (colon != std::string_view::npos) {
      if (authority.find(':', colon + 1u) != std::string_view::npos) {
        throw OneSayError::invalid_input("HTTP request URL has malformed host");
      }
      host_part = authority.substr(0, colon);
      try {
        out.port = generated::detail::parse_port(authority.substr(colon + 1u));
      } catch (const std::invalid_argument&) {
        throw OneSayError::invalid_input("HTTP request URL has invalid port");
      }
    }
    if (!generated::detail::is_valid_hostname(host_part)) {
      throw OneSayError::invalid_input("HTTP request URL has invalid hostname");
    }
    out.host = generated::detail::to_ascii_lower(host_part);
    while (!out.host.empty() && out.host.back() == '.') {
      out.host.pop_back();
    }
    out.host_header = out.host;
  }

  const bool is_default_port = (scheme == "https" && out.port == 443u) || (scheme == "http" && out.port == 80u);
  if (!is_default_port) {
    out.host_header += ":" + std::to_string(out.port);
  }
  out.is_loopback = ipv6_loopback || out.host == "localhost" || out.host == "127.0.0.1";
  if (tail.empty()) {
    out.target = "/";
  } else if (tail.front() == '?') {
    out.target = "/" + std::string(tail);
  } else {
    out.target = std::string(tail);
  }
  return out;
}

#if defined(_WIN32)
using SocketHandle = SOCKET;
inline constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;

struct WsaInitGuard {
  WsaInitGuard() {
    WSADATA wsa{};
    (void)WSAStartup(MAKEWORD(2, 2), &wsa);
  }
  ~WsaInitGuard() { WSACleanup(); }
};

void ensure_sockets_initialized() {
  static WsaInitGuard kGuard;
  (void)kGuard;
}

void close_socket(SocketHandle fd) noexcept {
  if (fd != kInvalidSocket) {
    closesocket(fd);
  }
}

bool set_nonblocking(SocketHandle fd, bool nonblocking) noexcept {
  u_long mode = nonblocking ? 1ul : 0ul;
  return ioctlsocket(fd, FIONBIO, &mode) == 0;
}

int poll_socket(SocketHandle fd, short events, int timeout_ms) noexcept {
  WSAPOLLFD pfd{};
  pfd.fd = fd;
  pfd.events = events;
  return WSAPoll(&pfd, 1, timeout_ms);
}

bool last_error_in_progress() noexcept {
  const int err = WSAGetLastError();
  return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS;
}
#else
using SocketHandle = int;
inline constexpr SocketHandle kInvalidSocket = -1;

void ensure_sockets_initialized() noexcept {}

void close_socket(SocketHandle fd) noexcept {
  if (fd != kInvalidSocket) {
    ::close(fd);
  }
}

bool set_nonblocking(SocketHandle fd, bool nonblocking) noexcept {
  const int flags = ::fcntl(fd, F_GETFL, 0);
  if (flags < 0) return false;
  return ::fcntl(fd, F_SETFL, nonblocking ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) == 0;
}

int poll_socket(SocketHandle fd, short events, int timeout_ms) noexcept {
  struct pollfd pfd{};
  pfd.fd = fd;
  pfd.events = events;
  return ::poll(&pfd, 1, timeout_ms);
}

bool last_error_in_progress() noexcept {
  return errno == EINPROGRESS || errno == EWOULDBLOCK || errno == EAGAIN;
}
#endif

struct ScopedSocket {
  SocketHandle fd{kInvalidSocket};
  ~ScopedSocket() { close_socket(fd); }
  ScopedSocket(const ScopedSocket&) = delete;
  ScopedSocket& operator=(const ScopedSocket&) = delete;
  explicit ScopedSocket(SocketHandle s = kInvalidSocket) : fd(s) {}
};

bool is_cancelled(const std::shared_ptr<std::atomic<bool>>& flag) noexcept {
  return flag && flag->load(std::memory_order_acquire);
}

int remaining_ms(const std::chrono::steady_clock::time_point& deadline) noexcept {
  const auto now = std::chrono::steady_clock::now();
  if (now >= deadline) return 0;
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
  return ms > std::numeric_limits<int>::max() ? std::numeric_limits<int>::max() : static_cast<int>(ms);
}

void wait_ready(
    SocketHandle fd,
    short events,
    const std::chrono::steady_clock::time_point& deadline,
    const std::shared_ptr<std::atomic<bool>>& cancel_flag) {
  while (true) {
    if (is_cancelled(cancel_flag)) {
      throw OneSayError::cancelled();
    }
    const int rem = remaining_ms(deadline);
    if (rem <= 0) {
      throw OneSayError::network("OneSay Control API HTTP request timed out", true);
    }
    const int slice = rem < 50 ? rem : 50;
    const int rc = poll_socket(fd, events, slice);
    if (rc > 0) return;
    if (rc == 0) continue;
#if !defined(_WIN32)
    if (errno == EINTR) continue;
#endif
    throw OneSayError::network("OneSay Control API HTTP socket poll failed", true);
  }
}

SocketHandle connect_loopback(
    const ParsedHttpUrl& parsed,
    const std::chrono::steady_clock::time_point& deadline,
    const std::shared_ptr<std::atomic<bool>>& cancel_flag) {
  ensure_sockets_initialized();

  struct addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;

  const std::string port_str = std::to_string(parsed.port);
  struct addrinfo* res = nullptr;
  const int gai = ::getaddrinfo(parsed.host.c_str(), port_str.c_str(), &hints, &res);
  if (gai != 0 || res == nullptr) {
    throw OneSayError::network("failed resolving loopback host '" + parsed.host + "'", true);
  }

  SocketHandle connected = kInvalidSocket;
  for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
    if (is_cancelled(cancel_flag)) {
      ::freeaddrinfo(res);
      throw OneSayError::cancelled();
    }
    SocketHandle fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd == kInvalidSocket) continue;
    (void)set_nonblocking(fd, true);

    const int rc = ::connect(fd, p->ai_addr, static_cast<int>(p->ai_addrlen));
    if (rc == 0) {
      connected = fd;
      break;
    }
    if (last_error_in_progress()) {
      try {
        wait_ready(fd, POLLOUT, deadline, cancel_flag);
      } catch (...) {
        close_socket(fd);
        ::freeaddrinfo(res);
        throw;
      }
      int so_error = 0;
#if defined(_WIN32)
      int err_len = static_cast<int>(sizeof(so_error));
      const int gso = ::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&so_error), &err_len);
#else
      socklen_t err_len = sizeof(so_error);
      const int gso = ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &err_len);
#endif
      if (gso == 0 && so_error == 0) {
        connected = fd;
        break;
      }
    }
    close_socket(fd);
  }
  ::freeaddrinfo(res);

  if (connected == kInvalidSocket) {
    throw OneSayError::network("failed connecting to loopback endpoint " + parsed.host_header, true);
  }
  return connected;
}

void send_all(
    SocketHandle fd,
    const char* data,
    std::size_t len,
    const std::chrono::steady_clock::time_point& deadline,
    const std::shared_ptr<std::atomic<bool>>& cancel_flag) {
  std::size_t sent = 0u;
  while (sent < len) {
    wait_ready(fd, POLLOUT, deadline, cancel_flag);
    const std::size_t chunk = (len - sent) > 65536u ? 65536u : (len - sent);
#if defined(_WIN32)
    const int n = ::send(fd, data + sent, static_cast<int>(chunk), 0);
#else
    const ssize_t n = ::send(fd, data + sent, chunk, 0);
#endif
    if (n > 0) {
      sent += static_cast<std::size_t>(n);
      continue;
    }
    if (n < 0 && last_error_in_progress()) continue;
    throw OneSayError::network("HTTP socket write failed", true);
  }
}

std::size_t recv_some(
    SocketHandle fd,
    char* buf,
    std::size_t cap,
    const std::chrono::steady_clock::time_point& deadline,
    const std::shared_ptr<std::atomic<bool>>& cancel_flag) {
  while (true) {
    wait_ready(fd, POLLIN, deadline, cancel_flag);
#if defined(_WIN32)
    const int n = ::recv(fd, buf, static_cast<int>(cap), 0);
#else
    const ssize_t n = ::recv(fd, buf, cap, 0);
#endif
    if (n > 0) return static_cast<std::size_t>(n);
    if (n == 0) return 0u;
    if (last_error_in_progress()) continue;
    throw OneSayError::network("HTTP socket read failed", true);
  }
}

bool parse_content_length_value(std::string_view raw, std::size_t& out) noexcept {
  const std::string_view s = trim_whitespace(raw);
  if (s.empty()) return false;
  std::size_t val = 0u;
  for (char ch : s) {
    if (ch < '0' || ch > '9') return false;
    const auto d = static_cast<std::size_t>(ch - '0');
    if (val > (std::numeric_limits<std::size_t>::max() - d) / 10u) return false;
    val = val * 10u + d;
  }
  out = val;
  return true;
}

bool parse_hex_size(std::string_view raw, std::size_t& out) noexcept {
  std::size_t pos = 0u;
  std::size_t val = 0u;
  bool has_digit = false;
  while (pos < raw.size()) {
    const char ch = raw[pos];
    std::size_t d = 0u;
    if (ch >= '0' && ch <= '9') d = static_cast<std::size_t>(ch - '0');
    else if (ch >= 'a' && ch <= 'f') d = static_cast<std::size_t>(10 + (ch - 'a'));
    else if (ch >= 'A' && ch <= 'F') d = static_cast<std::size_t>(10 + (ch - 'A'));
    else break;
    has_digit = true;
    if (val > (std::numeric_limits<std::size_t>::max() - d) / 16u) return false;
    val = (val << 4) | d;
    ++pos;
  }
  if (!has_digit) return false;
  // RFC 9112: optional BWS (SP / HTAB), then either ';' chunk-ext or end of line.
  while (pos < raw.size() && (raw[pos] == ' ' || raw[pos] == '\t')) {
    ++pos;
  }
  if (pos < raw.size() && raw[pos] != ';') {
    return false;
  }
  out = val;
  return true;
}

bool method_needs_zero_content_length(std::string_view method) noexcept {
  return equals_icase(method, "POST")
      || equals_icase(method, "PUT")
      || equals_icase(method, "PATCH");
}

// Shared validation enforced identically by both LoopbackHttpTransport and CurlHttpTransport.
ParsedHttpUrl validate_http_request(const HttpRequest& request) {
  if (request.max_response_bytes < 1u) {
    throw OneSayError::invalid_input("max_response_bytes must be >= 1");
  }
  if (request.timeout_ms <= 0 || request.timeout_ms > kMaxHttpTimeoutMs) {
    throw OneSayError::invalid_input("HTTP timeout_ms must be > 0 and <= 120000");
  }
  if (is_cancelled(request.cancel_flag)) {
    throw OneSayError::cancelled();
  }
  if (request.method.empty() || has_ascii_control(request.method) || has_any_whitespace(request.method)) {
    throw OneSayError::invalid_input("HTTP method is invalid");
  }
  for (const auto& kv : request.headers) {
    if (kv.first.empty()
        || has_ascii_control(kv.first)
        || has_any_whitespace(kv.first)
        || kv.first.find(':') != std::string::npos
        || has_ascii_control(kv.second)) {
      throw OneSayError::invalid_input(
          "HTTP header name or value contains forbidden control characters, whitespace, or ':'");
    }
  }
  const ParsedHttpUrl parsed = parse_and_validate_http_url(request.url);
  if (parsed.scheme == "http" && !parsed.is_loopback) {
    throw OneSayError::invalid_input(
        "plaintext HTTP is permitted only on loopback addresses (localhost, 127.0.0.1, [::1])");
  }
  return parsed;
}

} // namespace

std::optional<std::string_view> HttpRequest::find_header(std::string_view name) const noexcept {
  for (const auto& kv : headers) {
    if (equals_icase(kv.first, name)) {
      return std::string_view(kv.second);
    }
  }
  return std::nullopt;
}

std::optional<std::string_view> HttpResponse::find_header(std::string_view name) const noexcept {
  for (const auto& kv : headers) {
    if (equals_icase(kv.first, name)) {
      return std::string_view(kv.second);
    }
  }
  return std::nullopt;
}

HttpResponse LoopbackHttpTransport::send(const HttpRequest& request) {
  const ParsedHttpUrl parsed = validate_http_request(request);
  if (parsed.scheme == "https") {
    throw OneSayError::network(
        "LoopbackHttpTransport does not perform TLS; rebuild with -DONESAY_ENABLE_CURL=ON (CurlHttpTransport) or inject a custom HttpTransport",
        false);
  }

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(request.timeout_ms);
  ScopedSocket sock(connect_loopback(parsed, deadline, request.cancel_flag));

  std::string wire;
  wire.reserve(256u + request.body.size());
  wire += request.method + " " + parsed.target + " HTTP/1.1\r\n";
  wire += "Host: " + parsed.host_header + "\r\n";
  wire += "Connection: close\r\n";
  bool caller_supplied_cl = false;
  for (const auto& kv : request.headers) {
    if (equals_icase(kv.first, "Host") || equals_icase(kv.first, "Connection")) {
      continue;
    }
    if (equals_icase(kv.first, "Content-Length")) {
      if (request.body.empty()) {
        caller_supplied_cl = true;
        wire += kv.first + ": " + kv.second + "\r\n";
      }
      continue;
    }
    wire += kv.first + ": " + kv.second + "\r\n";
  }
  if (!request.body.empty()) {
    wire += "Content-Length: " + std::to_string(request.body.size()) + "\r\n";
  } else if (!caller_supplied_cl && method_needs_zero_content_length(request.method)) {
    wire += "Content-Length: 0\r\n";
  }
  wire += "\r\n";
  wire += request.body;

  send_all(sock.fd, wire.data(), wire.size(), deadline, request.cancel_flag);

  // Read response headers (bounded to kMaxResponseHeaderBytes).
  std::string raw_buf;
  raw_buf.reserve(4096u);
  std::size_t header_end = std::string::npos;
  char chunk[4096];
  while (header_end == std::string::npos) {
    const std::size_t n = recv_some(sock.fd, chunk, sizeof(chunk), deadline, request.cancel_flag);
    if (n == 0u) {
      throw OneSayError::network("HTTP peer closed connection before completing response headers", true);
    }
    raw_buf.append(chunk, n);
    header_end = raw_buf.find("\r\n\r\n");
    if (header_end == std::string::npos && raw_buf.size() > kMaxResponseHeaderBytes) {
      throw OneSayError::response_invalid("HTTP response headers exceeded 64 KiB limit");
    }
  }

  const std::string_view header_block(raw_buf.data(), header_end);
  const std::size_t first_crlf = header_block.find("\r\n");
  const std::string_view status_line = first_crlf == std::string_view::npos
      ? header_block
      : header_block.substr(0, first_crlf);

  // Parse "HTTP/1.x <code> ..."
  const std::size_t sp1 = status_line.find(' ');
  if (sp1 == std::string_view::npos || status_line.substr(0, 5) != "HTTP/") {
    throw OneSayError::response_invalid("malformed HTTP response status line");
  }
  const std::string_view after_sp1 = status_line.substr(sp1 + 1u);
  if (after_sp1.size() < 3u
      || after_sp1[0] < '1' || after_sp1[0] > '5'
      || after_sp1[1] < '0' || after_sp1[1] > '9'
      || after_sp1[2] < '0' || after_sp1[2] > '9'
      || (after_sp1.size() > 3u && after_sp1[3] != ' ')) {
    throw OneSayError::response_invalid("malformed HTTP status code");
  }
  HttpResponse resp;
  resp.status_code = (after_sp1[0] - '0') * 100 + (after_sp1[1] - '0') * 10 + (after_sp1[2] - '0');

  if (first_crlf != std::string_view::npos) {
    std::size_t line_pos = first_crlf + 2u;
    while (line_pos < header_block.size()) {
      const std::size_t next_crlf = header_block.find("\r\n", line_pos);
      const std::string_view line = next_crlf == std::string_view::npos
          ? header_block.substr(line_pos)
          : header_block.substr(line_pos, next_crlf - line_pos);
      const std::size_t colon = line.find(':');
      if (colon != std::string_view::npos) {
        const std::string_view name = trim_whitespace(line.substr(0, colon));
        const std::string_view val = trim_whitespace(line.substr(colon + 1u));
        if (!name.empty()) {
          resp.headers.emplace_back(std::string(name), std::string(val));
        }
      }
      if (next_crlf == std::string_view::npos) break;
      line_pos = next_crlf + 2u;
    }
  }

  const std::string request_id(resp.find_header(generated::kRequestIdHeader).value_or(std::string_view{}));

  // Refuse 3xx redirects immediately without reading redirect body or following Location.
  if (resp.status_code >= 300 && resp.status_code < 400) {
    throw OneSayError::redirect_refused(resp.status_code, request_id);
  }

  // No-body responses (204, 304, 1xx, HEAD).
  if (resp.status_code == 204 || resp.status_code == 304
      || (resp.status_code >= 100 && resp.status_code < 200)
      || equals_icase(request.method, "HEAD")) {
    return resp;
  }

  std::string body_buf = raw_buf.substr(header_end + 4u);

  const auto te_hdr = resp.find_header("Transfer-Encoding");
  const bool is_chunked = te_hdr.has_value()
      && generated::detail::to_ascii_lower(*te_hdr).find("chunked") != std::string::npos;

  // Validate ALL Content-Length response headers and reject invalid or conflicting duplicates.
  std::optional<std::size_t> validated_cl = std::nullopt;
  for (const auto& kv : resp.headers) {
    if (!equals_icase(kv.first, "Content-Length")) continue;
    std::size_t parsed_cl = 0u;
    if (!parse_content_length_value(kv.second, parsed_cl)) {
      throw OneSayError::response_invalid("invalid Content-Length header", resp.status_code, request_id);
    }
    if (validated_cl.has_value() && *validated_cl != parsed_cl) {
      throw OneSayError::response_invalid(
          "conflicting duplicate Content-Length headers", resp.status_code, request_id);
    }
    validated_cl = parsed_cl;
  }

  if (!is_chunked && validated_cl.has_value()) {
    const std::size_t expected_len = *validated_cl;
    if (expected_len > request.max_response_bytes) {
      throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
    }
    if (body_buf.size() > request.max_response_bytes) {
      throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
    }
    while (body_buf.size() < expected_len) {
      const std::size_t want = (expected_len - body_buf.size()) < sizeof(chunk)
          ? (expected_len - body_buf.size())
          : sizeof(chunk);
      const std::size_t n = recv_some(sock.fd, chunk, want, deadline, request.cancel_flag);
      if (n == 0u) {
        throw OneSayError::network("HTTP response body truncated before Content-Length", true);
      }
      body_buf.append(chunk, n);
      if (body_buf.size() > request.max_response_bytes) {
        throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
      }
    }
    if (body_buf.size() > expected_len) {
      body_buf.resize(expected_len);
    }
    resp.body = std::move(body_buf);
    return resp;
  }

  if (is_chunked) {
    std::string decoded;
    std::size_t cursor = 0u;
    auto ensure_bytes = [&](std::size_t need) {
      while (body_buf.size() - cursor < need) {
        const std::size_t n = recv_some(sock.fd, chunk, sizeof(chunk), deadline, request.cancel_flag);
        if (n == 0u) {
          throw OneSayError::network("truncated chunked HTTP response", true);
        }
        body_buf.append(chunk, n);
        if (body_buf.size() - cursor > request.max_response_bytes + 4096u) {
          throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
        }
      }
    };
    while (true) {
      std::size_t crlf = body_buf.find("\r\n", cursor);
      while (crlf == std::string::npos) {
        const std::size_t n = recv_some(sock.fd, chunk, sizeof(chunk), deadline, request.cancel_flag);
        if (n == 0u) {
          throw OneSayError::network("truncated chunk size line in HTTP response", true);
        }
        body_buf.append(chunk, n);
        if (body_buf.size() - cursor > 1024u) {
          throw OneSayError::response_invalid("chunk size line too long", resp.status_code, request_id);
        }
        crlf = body_buf.find("\r\n", cursor);
      }
      const std::string_view size_line(body_buf.data() + cursor, crlf - cursor);
      std::size_t chunk_len = 0u;
      if (!parse_hex_size(size_line, chunk_len)) {
        throw OneSayError::response_invalid("malformed HTTP chunk size", resp.status_code, request_id);
      }
      cursor = crlf + 2u;
      if (chunk_len == 0u) {
        break;
      }
      if (chunk_len > request.max_response_bytes
          || decoded.size() > request.max_response_bytes - chunk_len) {
        throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
      }
      ensure_bytes(chunk_len + 2u);
      decoded.append(body_buf.data() + cursor, chunk_len);
      cursor += chunk_len;
      if (body_buf[cursor] != '\r' || body_buf[cursor + 1u] != '\n') {
        throw OneSayError::response_invalid("missing CRLF after HTTP chunk data", resp.status_code, request_id);
      }
      cursor += 2u;
      if (cursor > 4096u) {
        body_buf.erase(0u, cursor);
        cursor = 0u;
      }
    }
    resp.body = std::move(decoded);
    return resp;
  }

  // Streaming read-until-EOF bounded strictly to max_response_bytes.
  if (body_buf.size() > request.max_response_bytes) {
    throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
  }
  while (true) {
    const std::size_t n = recv_some(sock.fd, chunk, sizeof(chunk), deadline, request.cancel_flag);
    if (n == 0u) break;
    if (n > request.max_response_bytes || body_buf.size() > request.max_response_bytes - n) {
      throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
    }
    body_buf.append(chunk, n);
  }
  resp.body = std::move(body_buf);
  return resp;
}

#ifdef ONESAY_ENABLE_CURL
namespace {

struct CurlWriteContext {
  std::string body{};
  std::size_t max_bytes{kControlMaxResponseBytes};
  bool overflowed{false};
};

struct CurlHeaderContext {
  std::vector<std::pair<std::string, std::string>> headers{};
};

std::size_t curl_write_cb(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
  auto* ctx = static_cast<CurlWriteContext*>(userdata);
  const std::size_t total = size * nmemb;
  if (total > ctx->max_bytes || ctx->body.size() > ctx->max_bytes - total) {
    ctx->overflowed = true;
    return 0u; // Abort transfer immediately.
  }
  ctx->body.append(ptr, total);
  return total;
}

std::size_t curl_header_cb(char* buffer, std::size_t size, std::size_t nitems, void* userdata) {
  auto* ctx = static_cast<CurlHeaderContext*>(userdata);
  const std::size_t total = size * nitems;
  std::string_view line(buffer, total);
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
    line.remove_suffix(1u);
  }
  const std::size_t colon = line.find(':');
  if (colon != std::string_view::npos) {
    const std::string_view k = trim_whitespace(line.substr(0, colon));
    const std::string_view v = trim_whitespace(line.substr(colon + 1u));
    if (!k.empty()) {
      ctx->headers.emplace_back(std::string(k), std::string(v));
    }
  }
  return total;
}

int curl_xferinfo_cb(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  const auto* flag = static_cast<const std::atomic<bool>*>(clientp);
  if (flag && flag->load(std::memory_order_acquire)) {
    return 1; // Non-zero aborts transfer with CURLE_ABORTED_BY_CALLBACK.
  }
  return 0;
}

struct CurlGlobalInitGuard {
  CurlGlobalInitGuard() {
    (void)curl_global_init(CURL_GLOBAL_DEFAULT);
  }
  ~CurlGlobalInitGuard() {
    curl_global_cleanup();
  }
};

void ensure_curl_initialized() {
  static CurlGlobalInitGuard kGuard;
  (void)kGuard;
}

} // namespace

HttpResponse CurlHttpTransport::send(const HttpRequest& request) {
  (void)validate_http_request(request);
  ensure_curl_initialized();

  CURL* curl = curl_easy_init();
  if (!curl) {
    throw OneSayError::network("failed initializing libcurl easy handle", true);
  }
  struct CurlGuard {
    CURL* handle;
    struct curl_slist* headers{nullptr};
    ~CurlGuard() {
      if (headers) curl_slist_free_all(headers);
      if (handle) curl_easy_cleanup(handle);
    }
  } guard{curl, nullptr};

  curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
  curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
  curl_easy_setopt(curl, CURLOPT_SSLVERSION, CURL_SSLVERSION_TLSv1_2);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(request.timeout_ms));
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500 // 7.85.0 added CURLOPT_PROTOCOLS_STR, an enum value, and deprecated CURLOPT_PROTOCOLS
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
#else
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif

  bool caller_supplied_cl = false;
  for (const auto& kv : request.headers) {
    if (equals_icase(kv.first, "Content-Length")) {
      caller_supplied_cl = true;
    }
    const std::string line = kv.first + ": " + kv.second;
    guard.headers = curl_slist_append(guard.headers, line.c_str());
  }
  if (!request.body.empty()) {
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.data());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()));
  } else if (!caller_supplied_cl && method_needs_zero_content_length(request.method)) {
    guard.headers = curl_slist_append(guard.headers, "Content-Length: 0");
  }
  if (guard.headers) {
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, guard.headers);
  }

  CurlWriteContext write_ctx;
  write_ctx.max_bytes = request.max_response_bytes;
  CurlHeaderContext header_ctx;
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &write_ctx);
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curl_header_cb);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &header_ctx);

  if (request.cancel_flag) {
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_xferinfo_cb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, request.cancel_flag.get());
  }

  const CURLcode rc = curl_easy_perform(curl);
  long status_code = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);

  HttpResponse resp;
  resp.status_code = static_cast<int>(status_code);
  resp.headers = std::move(header_ctx.headers);
  const std::string request_id(resp.find_header(generated::kRequestIdHeader).value_or(std::string_view{}));

  // Check 3xx redirect refusal BEFORE body overflow so oversized redirect bodies still report redirect_refused.
  if (resp.status_code >= 300 && resp.status_code < 400) {
    throw OneSayError::redirect_refused(resp.status_code, request_id);
  }
  if (write_ctx.overflowed) {
    throw OneSayError::response_too_large(request.max_response_bytes, resp.status_code, request_id);
  }
  if (rc == CURLE_ABORTED_BY_CALLBACK || is_cancelled(request.cancel_flag)) {
    throw OneSayError::cancelled();
  }
  if (rc != CURLE_OK) {
    throw OneSayError::network(std::string("OneSay Control API libcurl request failed: ") + curl_easy_strerror(rc), true);
  }
  resp.body = std::move(write_ctx.body);
  return resp;
}
#endif

std::shared_ptr<HttpTransport> create_default_transport() {
#ifdef ONESAY_ENABLE_CURL
  return std::make_shared<CurlHttpTransport>();
#else
  return std::make_shared<LoopbackHttpTransport>();
#endif
}

} // namespace onesay::control
