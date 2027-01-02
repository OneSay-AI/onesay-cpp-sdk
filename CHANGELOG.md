# Changelog

[English](CHANGELOG.md) | [简体中文](CHANGELOG.zh-CN.md)

## 0.2.3 (preview)

### Changed

- **Contract Protocols 11 and 12 are listed as served.** `kSdkContractProtocol` stays `5`, so the SDK's requests do not change by default. `kCurrentContractProtocol` is now `12`: a client that passes it to `contract_protocol` asks for protocol 12 after the update. To stay on protocol 10, pass `10`.
- **`DeviceSummary` can carry `call_setup` and the new `last_firmware_update`.** `listDevices` and `getDevice` now send the protocol you choose; from protocol 11 the service answers with these fields. `call_setup` says whether the Device's setup allows it to start a voice call, and `last_firmware_update` describes the last firmware update that did not hold.
- **New error code `ErrorCode::DeviceToolRevisionStale`** (`device_tool_revision_stale`, HTTP 409, not retryable).

## 0.2.2 (preview)

### Fixed

- **The SDK builds with `ONESAY_ENABLE_CURL=ON` and libcurl 7.85 or later.** The transport used an option that these versions mark as deprecated, and the default build stopped at the warning. It now uses the option that replaces it. Earlier libcurl versions build as before.
- **The ROS 2 example's build command names both folders.** `colcon` does not look for the example inside the SDK's folder by itself.

### Changed

- **The Quickstart's Consent example runs only when the visitor presses.** One press sends one request, and a failure or a missing answer is shown as not confirmed, never repeated by code. Check your own code if you copied the earlier example, which called both methods directly.
- **`ONESAY_WARNINGS_AS_ERRORS` is off by default**, so a warning from a newer compiler or library does not stop your build. Pass `-DONESAY_WARNINGS_AS_ERRORS=ON` to turn it on.
- **Contract Protocols 9 and 10 are listed as served.** The SDK accepts them when you choose a protocol; its default stays 5.
- **`DeviceSummary` has a new optional field, `call_setup`.** No served Contract Protocol returns it yet.

## 0.2.1 (preview)

### Changed

- **`MediaKeyController` replaces `E2eeKeyPoller`.** Media keys are read once at join (`refresh()`, which throws on failure) and refreshed only by LiveKit events: server rotation notices on topic `onesay.e2ee.rotate` (`on_rotation_notice`, filtered with `is_media_key_rotation_packet`), encryption errors, tracks from unknown publishers and reconnects (`on_encryption_error`, `on_track_subscribed`, `on_reconnected`), with one-shot backoff of 1, 2, 4, 8 and 16 s. The 15-second poll, `start()` / `stop()`, `poll_interval_ms`, `stats()`, the scheduled sender activation and the `derive_hkdf` option are removed: keys are installed as issued and LiveKit's key provider derives the frame keys. `on_local_track_published()` re-applies the active sender key index.

### Fixed

- **E2EE media keys in the generation key model.** From contract protocol 7 the service returns each publisher's `current_key` instead of epoch `keys`. The SDK now installs those keys (receivers first, then the local sender and its key index) and throws `sdk.rtc_encryption` when a response carries no installable key, instead of installing nothing and reporting success.
- **Sink exceptions fail closed, and the Quickstart sink no longer aborts the process.** An exception from your `MediaKeySink` that is not a `OneSayError` now becomes a non-retryable `sdk.rtc_encryption` `OneSayError` (`resource_state_invalid`, no key bytes in the message): `refresh()` throws it, and a background refresh reports it once to `failed` with no retry, instead of retrying five times. A `OneSayError` from the sink keeps its own retryability. A sender key counts as installed only after its key index is activated, so the next refresh activates it again, and `on_local_track_published()` reports a sink failure to `failed` instead of throwing into the LiveKit callback. The Quickstart sink no longer calls `FrameCryptor::setKeyIndex`, which aborts the process in released client-sdk-cpp builds (client-sdk-cpp issue 311, fixed by client-sdk-cpp pull request 312): it throws an `sdk.rtc_encryption` refusal unless the app defines `ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED`. With a released client-sdk-cpp, an E2EE connection allowed to publish is refused at `refresh()`, before it publishes; subscribe-only connections work.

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
