# Changelog

[English](CHANGELOG.md) | [简体中文](CHANGELOG.zh-CN.md)

## 0.1.0 (preview)

The initial preview release of OneSay C++ SDK (`onesay_sdk`). APIs may change during 0.x.

### Added

- **`onesay_control` (`onesay::control`):** Deterministic OpenAPI-generated specs and complete-type C++17 DTOs, thread-safe `ControlClient` (strictly rejecting `osp_*` server keys) and isolated `ServerClient`, zero-dependency RFC 6234 SHA-256 / RFC 2104 HMAC-SHA256 / RFC 5869 HKDF-SHA256 / constant-time equality / volatile memory zeroization, strict RFC 8259 JSON parser and canonical JSON + SHA-256 Consent digest engine, `AuthorityRevision`, `Idempotency-Key` validation/generation, RFC 8628 hardware pairing (`parse_pairing_qr_url`, `lookup_device_pairing`, `claim_device_pairing`, `list_my_devices` with zero-secret response guards), Standard Webhooks HMAC-SHA256 verification with key rotation and anti-replay checks, and pluggable `HttpTransport` (cross-platform WinSock2/POSIX `LoopbackHttpTransport` + opt-in `CurlHttpTransport`).
- **`onesay_rtc` (`onesay::rtc`):** Thread-safe pre-join `TokenSource` across Guest (with zeroizable in-memory `rejoin_secret` rotation and race-safe `clear_secrets()`), Authenticated (with HTTP 202 `:ready-<n>` polling and delegated guards), and Device (zero `OneSay-Registry-Digest`) modes; monotonic `(state, epoch)` `ConsentStateMachine` and non-intrusive `ConsentObserver`; opt-in 15-second `E2eeKeyPoller` with future-before-active installation and HKDF-SHA256 derivation; post-disconnect `fetch_call_end_reason`; and transparent `connect_livekit_room` composition helper for unmodified `livekit::Room`.
- **CMake & ROS 2 packaging:** Standard CMake `find_package(onesay_sdk)` / `add_subdirectory` support, `ros2/package.xml` for `colcon` workspaces, runnable `examples/voice_agent_quickstart.cpp`, and `examples/ros2_voice_node/`.

### Known limits

- Production HTTPS traffic requires enabling `-DONESAY_ENABLE_CURL=ON` (linking `libcurl`) or injecting a custom TLS `HttpTransport` implementation; the default zero-dependency `LoopbackHttpTransport` supports loopback `http://` only.
- Live media streaming requires linking unmodified upstream `livekit/client-sdk-cpp` in the host application and supplying a `livekit::Room` instance to `connect_livekit_room`.
