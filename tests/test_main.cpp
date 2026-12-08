#include "test_framework.hpp"

#include <cstring>
#include <iostream>
#include <string>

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
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace onesay_test {

namespace {

#if defined(_WIN32)
using Sock = SOCKET;
inline constexpr Sock kBadSock = INVALID_SOCKET;
void init_net() {
  static struct Guard {
    Guard() {
      WSADATA d{};
      (void)WSAStartup(MAKEWORD(2, 2), &d);
    }
    ~Guard() { WSACleanup(); }
  } kG;
  (void)kG;
}
void close_sock(Sock s) noexcept {
  if (s != kBadSock) closesocket(s);
}
int poll_read(Sock s, int ms) noexcept {
  WSAPOLLFD pfd{};
  pfd.fd = s;
  pfd.events = POLLIN;
  return WSAPoll(&pfd, 1, ms);
}
#else
using Sock = int;
inline constexpr Sock kBadSock = -1;
void init_net() noexcept {}
void close_sock(Sock s) noexcept {
  if (s != kBadSock) ::close(s);
}
int poll_read(Sock s, int ms) noexcept {
  struct pollfd pfd{};
  pfd.fd = s;
  pfd.events = POLLIN;
  return ::poll(&pfd, 1, ms);
}
#endif

std::string trim_sv(std::string_view s) {
  std::size_t a = 0u;
  while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  std::size_t b = s.size();
  while (b > a && (s[b - 1u] == ' ' || s[b - 1u] == '\t' || s[b - 1u] == '\r' || s[b - 1u] == '\n')) --b;
  return std::string(s.substr(a, b - a));
}

bool read_request_from_client(Sock client, LoopbackRawRequest& out) {
  std::string buf;
  char tmp[4096];
  std::size_t header_end = std::string::npos;
  while (header_end == std::string::npos) {
    if (poll_read(client, 2000) <= 0) return false;
#if defined(_WIN32)
    const int n = ::recv(client, tmp, static_cast<int>(sizeof(tmp)), 0);
#else
    const ssize_t n = ::recv(client, tmp, sizeof(tmp), 0);
#endif
    if (n <= 0) return false;
    buf.append(tmp, static_cast<std::size_t>(n));
    header_end = buf.find("\r\n\r\n");
    if (buf.size() > 65536u) return false;
  }

  const std::string_view hblock(buf.data(), header_end);
  const std::size_t first_crlf = hblock.find("\r\n");
  const std::string_view req_line = first_crlf == std::string_view::npos ? hblock : hblock.substr(0, first_crlf);
  const std::size_t sp1 = req_line.find(' ');
  const std::size_t sp2 = sp1 == std::string_view::npos ? std::string_view::npos : req_line.find(' ', sp1 + 1u);
  if (sp1 == std::string_view::npos || sp2 == std::string_view::npos) return false;
  out.method = std::string(req_line.substr(0, sp1));
  out.target = std::string(req_line.substr(sp1 + 1u, sp2 - sp1 - 1u));

  std::size_t content_len = 0u;
  if (first_crlf != std::string_view::npos) {
    std::size_t pos = first_crlf + 2u;
    while (pos < hblock.size()) {
      const std::size_t next = hblock.find("\r\n", pos);
      const std::string_view line = next == std::string_view::npos
          ? hblock.substr(pos) : hblock.substr(pos, next - pos);
      const std::size_t colon = line.find(':');
      if (colon != std::string_view::npos) {
        std::string k = trim_sv(line.substr(0, colon));
        std::string v = trim_sv(line.substr(colon + 1u));
        std::string lower_k = k;
        for (char& ch : lower_k) {
          if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        if (lower_k == "content-length") {
          content_len = static_cast<std::size_t>(std::stoull(v));
        }
        out.headers.emplace_back(std::move(k), std::move(v));
      }
      if (next == std::string_view::npos) break;
      pos = next + 2u;
    }
  }

  std::string body = buf.substr(header_end + 4u);
  while (body.size() < content_len) {
    if (poll_read(client, 2000) <= 0) return false;
#if defined(_WIN32)
    const int n = ::recv(client, tmp, static_cast<int>(sizeof(tmp)), 0);
#else
    const ssize_t n = ::recv(client, tmp, sizeof(tmp), 0);
#endif
    if (n <= 0) break;
    body.append(tmp, static_cast<std::size_t>(n));
  }
  if (body.size() > content_len) body.resize(content_len);
  out.body = std::move(body);
  return true;
}

} // namespace

LoopbackTestServer::LoopbackTestServer(RawHandler handler) : handler_(std::move(handler)) {
  init_net();
  Sock fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd == kBadSock) {
    throw std::runtime_error("LoopbackTestServer: socket() failed");
  }
  int reuse = 1;
  (void)::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = 0;
  if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    close_sock(fd);
    throw std::runtime_error("LoopbackTestServer: bind() failed");
  }
#if defined(_WIN32)
  int len = static_cast<int>(sizeof(addr));
#else
  socklen_t len = sizeof(addr);
#endif
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0) {
    close_sock(fd);
    throw std::runtime_error("LoopbackTestServer: getsockname() failed");
  }
  if (::listen(fd, 16) != 0) {
    close_sock(fd);
    throw std::runtime_error("LoopbackTestServer: listen() failed");
  }
  port_ = ntohs(addr.sin_port);
  listen_fd_ = static_cast<std::intptr_t>(fd);
  thread_ = std::thread([this]() { serve_loop(); });
}

LoopbackTestServer::~LoopbackTestServer() {
  stop();
}

void LoopbackTestServer::stop() noexcept {
  stop_requested_.store(true, std::memory_order_release);
  if (thread_.joinable()) {
    thread_.join();
  }
  if (listen_fd_ != -1) {
    close_sock(static_cast<Sock>(listen_fd_));
    listen_fd_ = -1;
  }
}

void LoopbackTestServer::serve_loop() {
  const Sock fd = static_cast<Sock>(listen_fd_);
  while (!stop_requested_.load(std::memory_order_acquire)) {
    const int rc = poll_read(fd, 50);
    if (rc <= 0) continue;
    Sock client = ::accept(fd, nullptr, nullptr);
    if (client == kBadSock) continue;

    LoopbackRawRequest req;
    if (read_request_from_client(client, req)) {
      request_count_.fetch_add(1, std::memory_order_acq_rel);
      std::string raw_resp;
      try {
        raw_resp = handler_(req);
      } catch (...) {
        raw_resp = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      }
      std::size_t sent = 0u;
      while (sent < raw_resp.size()) {
        const std::size_t chunk = (raw_resp.size() - sent) > 65536u ? 65536u : (raw_resp.size() - sent);
#if defined(_WIN32)
        const int n = ::send(client, raw_resp.data() + sent, static_cast<int>(chunk), 0);
#else
        const ssize_t n = ::send(client, raw_resp.data() + sent, chunk, 0);
#endif
        if (n <= 0) break;
        sent += static_cast<std::size_t>(n);
      }
    }
    close_sock(client);
  }
}

} // namespace onesay_test

int main() {
  int passed = 0;
  int failed = 0;

  // Verify multi-TU ODR linkage first.
  try {
    ONESAY_CHECK(onesay_test::verify_second_tu_odr());
    std::cout << "PASS multi_tu_odr_and_complete_json_box\n";
    ++passed;
  } catch (const std::exception& ex) {
    std::cerr << "FAIL multi_tu_odr_and_complete_json_box: " << ex.what() << "\n";
    ++failed;
  }

  for (const auto& tc : onesay_test::registry()) {
    try {
      tc.fn();
      std::cout << "PASS " << tc.name << "\n";
      ++passed;
    } catch (const std::exception& ex) {
      std::cerr << "FAIL " << tc.name << ": " << ex.what() << "\n";
      ++failed;
    } catch (...) {
      std::cerr << "FAIL " << tc.name << ": unknown exception\n";
      ++failed;
    }
  }

  std::cout << "SUMMARY passed=" << passed << " failed=" << failed << "\n";
  return failed == 0 ? 0 : 1;
}
