#pragma once
#ifndef ONESAY_TEST_LIVEKIT_STUB_LIVEKIT_H
#define ONESAY_TEST_LIVEKIT_STUB_LIVEKIT_H

// Compile-time signature stub matching unmodified upstream github.com/livekit/client-sdk-cpp
// (main/include/livekit/livekit.h) for offline -DONESAY_WITH_LIVEKIT_CPP=1 verification.

namespace livekit {

enum class LogLevel {
  Trace = 0,
  Debug = 1,
  Info = 2,
  Warn = 3,
  Error = 4,
};

inline bool& stub_initialized() noexcept {
  static bool initialized = false;
  return initialized;
}

inline int& stub_init_count() noexcept {
  static int count = 0;
  return count;
}

inline int& stub_shutdown_count() noexcept {
  static int count = 0;
  return count;
}

inline void initialize(const LogLevel& = LogLevel::Info) {
  stub_initialized() = true;
  ++stub_init_count();
}

inline void shutdown() {
  stub_initialized() = false;
  ++stub_shutdown_count();
}

} // namespace livekit

#endif // ONESAY_TEST_LIVEKIT_STUB_LIVEKIT_H
