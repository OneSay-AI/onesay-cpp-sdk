<picture><source media="(prefers-color-scheme: dark) and (max-width: 600px)" srcset="assets/banner-dark-640.png"><source media="(prefers-color-scheme: light) and (max-width: 600px)" srcset="assets/banner-light-640.png"><source media="(prefers-color-scheme: dark)" srcset="assets/banner-dark-1280.png"><img alt="OneSay C++ SDK: realtime voice for C++17, Linux, Windows, and ROS 2" src="assets/banner-light-1280.png" width="100%"></picture>

# OneSay C++ SDK

Add OneSay realtime voice, Control API, webhook verification, and RFC 8628 hardware companion pairing to C++17 native desktop, embedded Linux, Windows, and ROS 2 applications: zero external hard dependencies in the core libraries, OpenAPI-generated contracts, and transparent pre-join `TokenSource` composition with unmodified upstream [`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp).

**Preview** · C++17 · CMake 3.16+ / ROS 2 `colcon` · [English](README.md) | [简体中文](README.zh-CN.md)

> APIs may change while this SDK is in preview.

## Features

| Capability | Summary |
| --- | --- |
| LiveKit-native composition | `onesay::rtc::TokenSource` and `connect_livekit_room(room, token_source, options)` hand OneSay pre-join credentials straight to unmodified upstream `livekit::Room::connect(url, token, options)` without wrapping or hiding native media APIs |
| Pre-join admission modes | Guest call links (`POST /v1/agent-calls/join` with in-memory zeroized `rejoin_secret` rotation), authenticated Room admission (`POST /v1/rtc/connections` with HTTP 202 `:ready-<n>` polling), and device-initiated calls (`POST /v1/devices/{device_id}/agent-calls` with zero `OneSay-Registry-Digest`) |
| Zero external core dependencies | Pure C++17 standard library implementations of RFC 6234 SHA-256, RFC 2104 HMAC-SHA256, RFC 5869 HKDF-SHA256, constant-time comparison, secure volatile zeroization, RFC 8259 JSON, and canonical JSON — builds cleanly under `-std=c++17 -Wall -Wextra -Werror -pedantic` |
| Pluggable HTTP transport | Bounded `HttpTransport` interface (`1 MiB` Control / `64 KiB` RTC & Guest caps, 3xx redirect refusal, `http`/`https`-only schemes) with built-in WinSock2/POSIX loopback transport and opt-in `CurlHttpTransport` (`-DONESAY_ENABLE_CURL=ON`) |
| Visitor content consent | Thread-safe monotonic `(state, epoch)` `ConsentStateMachine` and non-intrusive `ConsentObserver` (zero-side-effect `on_reconnecting()`) plus guest grant/withdraw helpers |
| End-to-end encrypted media keys | `MediaKeyController` reads the connection's media keys once at join, installs them through the LiveKit key provider (peers first, then the local sender and its active key index), and refreshes them only on a server rotation notice over LiveKit data, an encryption error, a track from an unknown publisher, or a reconnect. No polling; key buffers are zeroized after each install. With a released client-sdk-cpp, an E2EE connection allowed to publish is refused at join (see the Quickstart); subscribe-only connections work |
| Hardware pairing & webhooks | RFC 8628 QR URL parser (`parse_pairing_qr_url`) with Crockford Base32 normalization and zero-secret response guards, plus Standard Webhooks constant-time HMAC-SHA256 verification with key rotation and anti-replay checks |
| ROS 2 friendly | Ready for CMake `add_subdirectory` / `find_package(onesay_sdk)` and `colcon build` via `ros2/package.xml`, with a complete ROS 2 voice node example in `examples/ros2_voice_node/` |

## Architecture

| Target | Namespace | Purpose |
| --- | --- | --- |
| `onesay_control` (`onesay::control`) | `onesay::control` | Generated OpenAPI specs and DTOs, `ControlClient` (rejects `osp_*`), isolated `ServerClient` (permits `osp_*`), crypto, RFC 8259 JSON, canonical JSON + Consent digests, `AuthorityRevision`, `Idempotency-Key`, hardware pairing, Standard Webhooks, and `HttpTransport` |
| `onesay_rtc` (`onesay::rtc`) | `onesay::rtc` | `TokenSource` (Guest / Authenticated / Device), monotonic `ConsentStateMachine` + `ConsentObserver`, `MediaKeyController` for E2EE media keys, post-disconnect `fetch_call_end_reason`, and transparent `connect_livekit_room` bridge |
| `onesay_sdk` (`onesay::sdk`) | Umbrella | INTERFACE target bundling `onesay::control` and `onesay::rtc` with `#include "onesay/onesay.hpp"` |

## Requirements

- **C++17 compiler:** GCC 9+, Clang 11+, or MSVC 2019+ (`-std=c++17`, strict `-Wall -Wextra -Werror -pedantic` clean).
- **CMake 3.16 or later** (or ROS 2 Humble / Jazzy `colcon`).
- **Optional production TLS transport:** `libcurl` (`-DONESAY_ENABLE_CURL=ON`) or a custom `onesay::control::HttpTransport` adapter.
- **Optional realtime WebRTC peer:** Unmodified [`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp) composed directly by your application.
- **OneSay account and project.** Defaults to `OneSayEnvironment::production()` (`https://api.onesay.com`). Pass `OneSayEnvironment::custom(url)` for another regional node; realtime media URLs come dynamically from pre-join admission.

## Installation

### CMake `add_subdirectory` / `FetchContent`

```bash
git clone --branch v0.2.1 https://github.com/OneSay-AI/onesay-cpp-sdk.git third_party/onesay-cpp-sdk
```

```cmake
add_subdirectory(third_party/onesay-cpp-sdk)
target_link_libraries(my_app PRIVATE onesay::sdk)
```

Enable libcurl for production HTTPS traffic:

```bash
cmake -S . -B build -DONESAY_ENABLE_CURL=ON -DONESAY_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Installed package (`find_package`) or ROS 2 `colcon`

```cmake
find_package(onesay_sdk REQUIRED)
target_link_libraries(my_robot_node PRIVATE onesay_sdk::onesay_sdk)
```

For ROS 2 workspaces, see [`ros2/README.md`](ros2/README.md) and [`examples/ros2_voice_node/README.md`](examples/ros2_voice_node/README.md).

## Quick start

### Guest AI Agent call with unmodified `livekit::Room`

```cpp
#include "onesay/onesay.hpp"
#include <livekit/livekit.h>
#include <livekit/room.h>

onesay::rtc::GuestTokenSourceConfig cfg;
cfg.environment = onesay::control::generated::OneSayEnvironment::production();
cfg.join_secret = join_secret;
cfg.display_name = "Robot Visitor";

auto token_source = onesay::rtc::TokenSource::create_guest(cfg);

livekit::initialize();
{
  livekit::Room room;
  livekit::RoomOptions room_opts;
  room_opts.auto_subscribe = true;
  auto result = onesay::rtc::connect_livekit_room(room, token_source, room_opts);

  // Caller owns room directly; on hangup, disconnect before room destruction and shutdown:
  room.disconnect();
}
token_source->clear_secrets();
livekit::shutdown();
```

### Hardware companion QR pairing (RFC 8628)

```cpp
#include "onesay/onesay.hpp"

auto parsed = onesay::control::parse_pairing_qr_url(scanned_url);

onesay::control::ControlClientConfig cfg;
cfg.environment = onesay::control::generated::OneSayEnvironment::production();
cfg.token_provider = []() { return fetch_short_lived_user_bearer_token(); };
onesay::control::ControlClient client(cfg);

auto preview = client.lookup_device_pairing(parsed.user_code);
onesay::control::generated::DevicePairingConfirmRequest confirm;
confirm.user_code = parsed.user_code;
confirm.workspace_mode = "personal_default";
auto claimed = client.claim_device_pairing(confirm);
auto devices = client.list_my_devices();
```

Key notes:

- **Default environment:** `OneSayEnvironment::production()` targets `https://api.onesay.com`. Pass `OneSayEnvironment::custom(url)` for another regional node.
- **Short-lived client tokens vs backend keys:** Public and embedded apps use `ControlClient`, which strictly rejects `osp_*` server keys both at construction and on every `token_provider` call. Trusted backend services use `ServerClient`.
- **Server-authoritative JWT expiry:** The SDK never compares JWT `exp` claims against the local system clock, avoiding false failures under embedded clock skew.
- **Audio ownership:** The SDK never touches PortAudio, ALSA, PulseAudio, WASAPI, or CoreAudio singletons; stock `livekit::Room` and your application retain sole audio ownership.

For a full walkthrough covering authenticated rooms, device calls, end-to-end encrypted media keys, visitor consent, webhooks, and ROS 2 nodes, see the [Quickstart](docs/QUICKSTART.md).

## Examples

| Example | Shows |
| --- | --- |
| [`examples/voice_agent_quickstart.cpp`](examples/README.md) | Runnable end-to-end guest voice call with `connect_livekit_room`, monotonic `ConsentObserver`, and RFC 8628 hardware pairing |
| [`examples/ros2_voice_node`](examples/ros2_voice_node/README.md) | ROS 2 (`rclcpp`) robotics voice node pattern combining `TokenSource::create_device`, `ConsentObserver`, and stock `livekit::Room` |

## Documentation

- [Quickstart: C++17 AI Agent call, hardware pairing, and ROS 2](docs/QUICKSTART.md)
- [ROS 2 / colcon integration guide](ros2/README.md)
- [Examples overview](examples/README.md)
- [OneSay Developer Portal & API Reference](https://developers.onesay.com)
- [Changelog](CHANGELOG.md)

## Security

Assume client binaries, robotics devices, protocols, and connection material handled on device can be inspected by untrusted clients. Client-side checks grant no authority; OneSay enforces all authorization, consent, delegation, and quota checks on the server.

Never embed `osp_*` server keys in client applications, and never log real credentials or seat secrets.

To report a vulnerability, see [SECURITY.md](SECURITY.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md).

## Contact

- SDK questions: `sdk@onesay.com`
- Security reports: `security@onesay.com` (see [SECURITY.md](SECURITY.md))

## License

OneSay's own source code is licensed under the Apache License 2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE).

Optional third-party packages retain their own licenses (including `livekit/client-sdk-cpp` and `libcurl`) and are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
