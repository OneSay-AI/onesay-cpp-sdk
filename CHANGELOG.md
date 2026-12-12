# Changelog

[English](CHANGELOG.md) | [简体中文](CHANGELOG.zh-CN.md)

## 0.2.0 (preview)

### Changed

- **Device mode defaults to the Agent profile `call`.** `onesay::rtc::kDefaultDeviceAgentProfile` is now `call`: the Environment's realtime AI Agent and the one Agent profile OneSay offers. The earlier default, `voice.realtime.v1`, is not an Agent profile, so no Agent joined those calls. The service refuses any other profile with 404 `resource_not_found` (`details.resource` is `agent_profile`) before it creates anything.
- **Generated OpenAPI spec and models updated for Contract Protocols 5–8.** Regenerated `generated_spec.hpp` and `generated_models.hpp` with served Contract Protocols `{5, 6, 7, 8}`, `getRTCMediaKeys` protocol declaration support, published Agent Profile error codes and grants, and generation-based `RtcMediaKeysResource` (`key_model`, `current_key`, optional `keys` and `expires_at`) DTO updates.
- **Generation-based E2EE parsing, secure zeroization, and stamped `0.2.0` CMake/ROS 2 manifests.** Updated `json.cpp` and `e2ee.cpp` to parse `key_model` / `current_key`, handle optional `keys` lists, and zeroize `current_key` material via `ScopedResourceKeysZeroizer`; exported `CMakeLists.txt` and ROS 2 `package.xml` manifests stamp version `0.2.0`.

### Fixed

- **Control client unit test fixture lifetime.** Fixed an object lifetime issue in `tests/test_control_client.cpp`.

## 0.1.0 (preview)

The initial preview release of OneSay C++ SDK (`onesay_sdk`). APIs may change during 0.x.

### Added

- **`onesay_control` (`onesay::control`):** Deterministic OpenAPI-generated specs and complete-type C++17 DTOs, thread-safe `ControlClient` (strictly rejecting `osp_*` server keys) and isolated `ServerClient`, zero-dependency RFC 6234 SHA-256 / RFC 2104 HMAC-SHA256 / RFC 5869 HKDF-SHA256 / constant-time equality / volatile memory zeroization, strict RFC 8259 JSON parser and canonical JSON + SHA-256 Consent digest engine, `AuthorityRevision`, `Idempotency-Key` validation/generation, RFC 8628 hardware pairing (`parse_pairing_qr_url`, `lookup_device_pairing`, `claim_device_pairing`, `list_my_devices` with zero-secret response guards), Standard Webhooks HMAC-SHA256 verification with key rotation and anti-replay checks, and pluggable `HttpTransport` (cross-platform WinSock2/POSIX `LoopbackHttpTransport` + opt-in `CurlHttpTransport`).
- **`onesay_rtc` (`onesay::rtc`):** Thread-safe pre-join `TokenSource` across Guest (with zeroizable in-memory `rejoin_secret` rotation and race-safe `clear_secrets()`), Authenticated (with HTTP 202 `:ready-<n>` polling and delegated guards), and Device (zero `OneSay-Registry-Digest`) modes; monotonic `(state, epoch)` `ConsentStateMachine` and non-intrusive `ConsentObserver`; opt-in 15-second `E2eeKeyPoller` with future-before-active installation and HKDF-SHA256 derivation; post-disconnect `fetch_call_end_reason`; and transparent `connect_livekit_room` composition helper for unmodified `livekit::Room`.
- **CMake & ROS 2 packaging:** Standard CMake `find_package(onesay_sdk)` / `add_subdirectory` support, `ros2/package.xml` for `colcon` workspaces, runnable `examples/voice_agent_quickstart.cpp`, and `examples/ros2_voice_node/`.

### Known limits

- Production HTTPS traffic requires enabling `-DONESAY_ENABLE_CURL=ON` (linking `libcurl`) or injecting a custom TLS `HttpTransport` implementation; the default zero-dependency `LoopbackHttpTransport` supports loopback `http://` only.
- Live media streaming requires linking unmodified upstream `livekit/client-sdk-cpp` in the host application and supplying a `livekit::Room` instance to `connect_livekit_room`.
