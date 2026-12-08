# Quickstart: C++17 AI Agent call, hardware pairing, and ROS 2

[English](QUICKSTART.md) | [简体中文](QUICKSTART.zh-CN.md)

Build OneSay C++ SDK with CMake (or ROS 2 `colcon`), connect an unmodified `livekit::Room` to a OneSay AI Agent voice call, synchronize visitor content consent, verify Standard Webhooks on backend services, and pair OneSay OS hardware via RFC 8628 QR codes.

## Prerequisites

- A C++17 compiler (GCC 9+, Clang 11+, or MSVC 2019+) and CMake 3.16+.
- For production HTTPS transport: `libcurl` (`-DONESAY_ENABLE_CURL=ON`) or a custom `onesay::control::HttpTransport`.
- For realtime WebRTC media: unmodified [`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp).
- A OneSay account and project. Defaults to `OneSayEnvironment::production()` (`https://api.onesay.com`); pass `OneSayEnvironment::custom(url)` for another regional node.
- For guest AI Agent calls: a 43-character `join_secret` minted by your backend or Agent Call Link.
- For authenticated rooms and hardware pairing: a short-lived user bearer token returned by your `token_provider` (never an `osp_*` server API key in `ControlClient`).

## 1. Build and run unit tests

```bash
cmake -S . -B build -DONESAY_BUILD_TESTS=ON -DONESAY_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

To enable `CurlHttpTransport` for production HTTPS:

```bash
cmake -S . -B build -DONESAY_ENABLE_CURL=ON -DONESAY_BUILD_TESTS=ON
cmake --build build --parallel
```

## 2. Join a guest AI Agent call with `livekit::Room`

```cpp
#include "onesay/onesay.hpp"
#include <livekit/livekit.h>
#include <livekit/room.h>

onesay::rtc::GuestTokenSourceConfig cfg;
cfg.environment = onesay::control::generated::OneSayEnvironment::production();
cfg.join_secret = join_secret;
cfg.display_name = "Visitor";

auto token_source = onesay::rtc::TokenSource::create_guest(cfg);

livekit::initialize();
{
  livekit::Room room;
  livekit::RoomOptions room_opts;
  room_opts.auto_subscribe = true;
  auto result = onesay::rtc::connect_livekit_room(room, token_source, room_opts);
```

`connect_livekit_room` calls `token_source->fetch()`, invokes upstream `room.connect(mat.server_url, mat.participant_token, room_opts)` directly with zero outer timeout wrapper, and securely zeroizes `mat.participant_token` immediately on return or exception. Always pass `livekit::RoomOptions` (the 3-argument overload) when targeting unmodified `livekit/client-sdk-cpp`, and keep `livekit::Room` construction and destruction inside `livekit::initialize()` / `livekit::shutdown()`. All upstream audio, video, data, text/byte streams, and RPC APIs on `room` remain directly owned by your application.

## 3. Observe and update visitor content consent

```cpp
auto state_machine = std::make_shared<onesay::rtc::ConsentStateMachine>();
onesay::rtc::ConsentObserver observer(state_machine, token_source);

// Forward stock LiveKit RoomDelegate lowerCamelCase callbacks directly
// (onConnectionStateChanged, onReconnecting, onReconnected, onParticipantAttributesChanged):
observer.on_connected(local_participant_attributes);
observer.on_reconnecting(); // guaranteed zero-side-effect
observer.on_reconnected(local_participant_attributes);
observer.on_participant_attributes_changed(
    participant_identity,
    local_identity,
    participant_attributes,
    changed_attributes);

// Mutate visitor consent using the guest token source's in-memory seat secrets:
observer.grant_visitor_consent("2026-12-08");
observer.withdraw_visitor_consent();
```

## 4. End the call cleanly

Disconnect and destroy `livekit::Room` before `livekit::shutdown()`, zeroize in-memory seat secrets on hangup, and allocate a fresh `TokenSource` and `livekit::Room` for the next call:

```cpp
  room.disconnect();
}
token_source->clear_secrets();
livekit::shutdown();
```

If you need the authoritative OneSay business termination reason (such as `budget_exceeded` or `consent_revoked`), query `onesay::rtc::fetch_call_end_reason` after `room.disconnect()` — never poll while the room is active.

## 5. Authenticated rooms and device-initiated calls

### Authenticated room (`POST /v1/rtc/connections`)

```cpp
onesay::control::ControlClientConfig cc_cfg;
cc_cfg.token_provider = []() { return fetch_short_lived_user_bearer_token(); };
auto client = std::make_shared<onesay::control::ControlClient>(cc_cfg);

onesay::rtc::AuthenticatedTokenSourceConfig auth_cfg;
auth_cfg.control_client = client;
auth_cfg.room_id = room_id;
auth_cfg.app_session_id = app_session_id;

auto token_source = onesay::rtc::TokenSource::create_authenticated(auth_cfg);
auto result = onesay::rtc::connect_livekit_room(room, token_source, room_opts);
```

HTTP `202` room preparation responses are retried automatically using bounded `<base_key>:ready-<n>` idempotency keys (pre-checked against the 255-byte ceiling before sleeping).

### Device-initiated robotics call (`POST /v1/devices/{device_id}/agent-calls`)

```cpp
onesay::rtc::DeviceTokenSourceConfig dev_cfg;
dev_cfg.device_id = device_id;
dev_cfg.device_token_provider = []() { return fetch_short_lived_device_token(); };

auto token_source = onesay::rtc::TokenSource::create_device(dev_cfg);
auto result = onesay::rtc::connect_livekit_room(room, token_source, room_opts);
```

Device-principal requests automatically omit `OneSay-Registry-Digest`. See [`examples/ros2_voice_node/README.md`](../examples/ros2_voice_node/README.md) for a full ROS 2 `rclcpp` node layout.

## 6. Hardware companion QR pairing (RFC 8628)

```cpp
auto parsed = onesay::control::parse_pairing_qr_url(scanned_url);

onesay::control::ControlClientConfig cfg;
cfg.token_provider = []() { return fetch_short_lived_user_bearer_token(); };
onesay::control::ControlClient client(cfg);

auto preview = client.lookup_device_pairing(parsed.user_code);
onesay::control::generated::DevicePairingConfirmRequest confirm;
confirm.user_code = parsed.user_code;
confirm.workspace_mode = "personal_default";
auto claimed = client.claim_device_pairing(confirm);
auto devices = client.list_my_devices();
```

## 7. Backend Standard Webhooks verification (`ServerClient` & `webhooks.hpp`)

```cpp
onesay::control::WebhookVerifyOptions opts;
opts.tolerance_secs = 300;
auto event = onesay::control::parse_webhook_event(
    inbound_headers,
    raw_body,
    std::vector<std::string>{active_whsec, previous_whsec},
    opts);
```

## Troubleshooting

| Error / symptom | Meaning and action |
| --- | --- |
| `sdk.forbidden_server_credential` | An `osp_*` server API key was passed to `ControlClient` — supply a short-lived bearer token or use `ServerClient` on trusted backends |
| `sdk.redirect_refused` | Transport refused an HTTP 3xx redirect — verify your configured `OneSayEnvironment` base URL |
| `sdk.response_too_large` | Response exceeded `1 MiB` (Control) or `64 KiB` (RTC/Guest) streaming cap |
| `sdk.rtc_room_preparing` | Room preparation did not finish or a delegated request returned HTTP 202 — obtain a fresh Consent-bound retry |
| `sdk.request_cancelled` after `clear_secrets()` | Expected — allocate a fresh `TokenSource` for each new call |

## Next

- [ROS 2 / colcon integration](../ros2/README.md)
- [Examples overview](../examples/README.md)
- [OneSay Developer Portal & API Reference](https://developers.onesay.com)
- [OneSay Go SDK](https://github.com/OneSay-AI/onesay-go-sdk)
- [OneSay Python SDK](https://github.com/OneSay-AI/onesay-python-sdk)
