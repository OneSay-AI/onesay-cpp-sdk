#pragma once
#ifndef ONESAY_CPP_TEST_FRAMEWORK_HPP
#define ONESAY_CPP_TEST_FRAMEWORK_HPP

#include <atomic>
#include <cstdint>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace onesay_test {

struct TestCase {
  std::string name;
  std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> kTests;
  return kTests;
}

struct Registrar {
  Registrar(std::string name, std::function<void()> fn) {
    registry().push_back(TestCase{std::move(name), std::move(fn)});
  }
};

#define ONESAY_CONCAT_INNER(a, b) a##b
#define ONESAY_CONCAT(a, b) ONESAY_CONCAT_INNER(a, b)
#define ONESAY_TEST(name)                                                                \
  static void ONESAY_CONCAT(onesay_test_fn_, __LINE__)();                                \
  static const ::onesay_test::Registrar ONESAY_CONCAT(onesay_test_reg_, __LINE__)(       \
      (name), &ONESAY_CONCAT(onesay_test_fn_, __LINE__));                                \
  static void ONESAY_CONCAT(onesay_test_fn_, __LINE__)()

inline void fail(const char* file, int line, const std::string& msg) {
  std::ostringstream oss;
  oss << file << ":" << line << ": " << msg;
  throw std::runtime_error(oss.str());
}

#define ONESAY_CHECK(cond)                                                               \
  do {                                                                                   \
    if (!(cond)) {                                                                       \
      ::onesay_test::fail(__FILE__, __LINE__, std::string("check failed: ") + #cond);    \
    }                                                                                    \
  } while (false)

#define ONESAY_CHECK_EQ(actual, expected)                                                \
  do {                                                                                   \
    const auto _act = (actual);                                                          \
    const auto _exp = (expected);                                                        \
    if (!(_act == _exp)) {                                                               \
      std::ostringstream _oss;                                                           \
      _oss << "equality failed (" << #actual << " == " << #expected << "): actual=["     \
           << _act << "] expected=[" << _exp << "]";                                     \
      ::onesay_test::fail(__FILE__, __LINE__, _oss.str());                               \
    }                                                                                    \
  } while (false)

#define ONESAY_CHECK_THROWS(expr, ExcType)                                               \
  do {                                                                                   \
    bool _caught = false;                                                                \
    try {                                                                                \
      (void)(expr);                                                                      \
    } catch (const ExcType&) {                                                           \
      _caught = true;                                                                    \
    }                                                                                    \
    if (!_caught) {                                                                      \
      ::onesay_test::fail(__FILE__, __LINE__,                                            \
                          std::string("expected exception ") + #ExcType + " from " + #expr); \
    }                                                                                    \
  } while (false)

// Minimal cross-platform loopback TCP HTTP/1.1 test server bound to 127.0.0.1:<ephemeral_port>.
struct LoopbackRawRequest {
  std::string method{};
  std::string target{};
  std::vector<std::pair<std::string, std::string>> headers{};
  std::string body{};
};

class LoopbackTestServer {
 public:
  // Handler receives parsed request and returns raw HTTP/1.1 wire bytes to send back.
  using RawHandler = std::function<std::string(const LoopbackRawRequest&)>;

  explicit LoopbackTestServer(RawHandler handler);
  ~LoopbackTestServer();

  LoopbackTestServer(const LoopbackTestServer&) = delete;
  LoopbackTestServer& operator=(const LoopbackTestServer&) = delete;

  std::uint16_t port() const noexcept { return port_; }
  std::string base_url() const { return "http://127.0.0.1:" + std::to_string(port_); }
  int request_count() const noexcept { return request_count_.load(std::memory_order_acquire); }

  void stop() noexcept;

 private:
  void serve_loop();

  RawHandler handler_;
  std::intptr_t listen_fd_{-1};
  std::uint16_t port_{0};
  std::atomic<bool> stop_requested_{false};
  std::atomic<int> request_count_{0};
  std::thread thread_;
};

// Helper declared in test_second_tu.cpp to verify multi-TU ODR linkage.
bool verify_second_tu_odr();

} // namespace onesay_test

#endif // ONESAY_CPP_TEST_FRAMEWORK_HPP
