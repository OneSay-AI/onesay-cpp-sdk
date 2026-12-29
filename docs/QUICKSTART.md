# Quickstart: C++17 AI Agent call, hardware pairing, and ROS 2

[English](QUICKSTART.md) | [简体中文](QUICKSTART.zh-CN.md)

Build OneSay C++ SDK with CMake (or ROS 2 `colcon`), connect an unmodified `livekit::Room` to a OneSay AI Agent voice call, keep end-to-end encrypted media keys current, synchronize visitor content consent, verify Standard Webhooks on backend services, and pair OneSay OS hardware via RFC 8628 QR codes.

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

// The visitor's own press sends one request; a failure is shown and never repeated by code.
allow_button.on_press([&] {
  try {
    observer.grant_visitor_consent("v1");
  } catch (const onesay::control::OneSayError&) {
    show_message("We couldn't confirm your choice. Please press again.");
  }
});
withdraw_button.on_press([&] {
  try {
    observer.withdraw_visitor_consent();
  } catch (const onesay::control::OneSayError&) {
    show_message("We couldn't confirm the withdrawal. Please press again.");
  }
});
```

**Only the visitor's own press gives or withdraws Consent.** Call the grant and withdraw methods only in the handler of that press: never at the join, on a reconnect, on a timer or in the background. One press sends one request. When it fails or no answer arrives, say that it is not confirmed and let the visitor press again; code never repeats it, even when the error is marked retryable. Until then, show Consent as unconfirmed, not as declined: the request may already have taken effect. Show Consent as withdrawn only after the request has succeeded.

## 4. End the call cleanly

Wait until the visitor hangs up, take the press handlers off the buttons (they hold references to `observer`), then disconnect and destroy `livekit::Room` before `livekit::shutdown()`, zeroize in-memory seat secrets on hangup, and allocate a fresh `TokenSource` and `livekit::Room` for the next call:

```cpp
  // Your application's own wait: returns when the visitor hangs up.
  wait_for_hang_up();
  // Your on_press(nullptr) must return only after a running handler has ended: no press may reach observer after this scope ends.
  allow_button.on_press(nullptr);
  withdraw_button.on_press(nullptr);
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

## 6. End-to-end encrypted media keys

When the admission reports `capabilities.e2ee`, connect with LiveKit E2EE in per-participant key mode and let `onesay::rtc::MediaKeyController` keep the keys current. OneSay issues one 32-byte key per publisher and key generation, in ring slot `key_generation % 16`; LiveKit derives the frame keys from it with HKDF.

```cpp
// Installs keys through the upstream livekit::E2EEManager of your Room.
class LiveKitMediaKeySink final : public onesay::rtc::MediaKeySink {
 public:
  explicit LiveKitMediaKeySink(livekit::Room& room) : room_(room) {}

  void install_media_key(const std::vector<std::uint8_t>& key, const std::string& identity, int key_index) override {
    auto manager = room_.e2eeManager().lock();
    auto provider = manager ? manager->keyProvider().lock() : nullptr;
    if (!provider) throw std::runtime_error("LiveKit E2EE is not enabled");
    provider->setKey(identity, key, key_index);
  }

  void activate_sender_key_index(int key_index, const std::string& identity) override {
#ifdef ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED
    // Define it only when client-sdk-cpp contains client-sdk-cpp pull request 312.
    auto manager = room_.e2eeManager().lock();
    if (!manager) throw std::runtime_error("LiveKit E2EE is not enabled");
    for (auto& cryptor : manager->frameCryptors()) {
      if (cryptor.participantIdentity() == identity) cryptor.setKeyIndex(key_index);
    }
#else
    // Released client-sdk-cpp aborts the process in FrameCryptor::setKeyIndex: refuse instead.
    (void)key_index;
    (void)identity;
    throw onesay::control::OneSayError(onesay::control::generated::ErrorCode::ResourceStateInvalid,
        "resource_state_invalid", 0, "sdk.rtc_encryption",
        "This LiveKit C++ SDK build cannot set the sender key index.");
#endif
  }

 private:
  livekit::Room& room_;
};

// Forwards the upstream RoomDelegate events the keys depend on (a Room has one delegate:
// add these overrides to yours if you already have one).
class MediaKeyEvents final : public livekit::RoomDelegate {
 public:
  explicit MediaKeyEvents(onesay::rtc::MediaKeyController& keys) : keys_(keys) {}

  void onUserPacketReceived(livekit::Room&, const livekit::UserDataPacketEvent& ev) override {
    if (onesay::rtc::is_media_key_rotation_packet(ev.participant != nullptr,
            ev.kind == livekit::DataPacketKind::Reliable, ev.topic, ev.data.size())) {
      keys_.on_rotation_notice(ev.data);
    }
  }
  void onE2eeStateChanged(livekit::Room&, const livekit::E2eeStateChangedEvent& ev) override {
    using livekit::EncryptionState;
    if (ev.state == EncryptionState::EncryptionFailed || ev.state == EncryptionState::DecryptionFailed ||
        ev.state == EncryptionState::MissingKey || ev.state == EncryptionState::InternalError) {
      keys_.on_encryption_error(ev.participant ? ev.participant->identity() : std::string());
    }
  }
  void onTrackSubscribed(livekit::Room&, const livekit::TrackSubscribedEvent& ev) override {
    if (ev.participant) keys_.on_track_subscribed(ev.participant->identity());
  }
  void onReconnected(livekit::Room&, const livekit::ReconnectedEvent&) override { keys_.on_reconnected(); }
  void onLocalTrackPublished(livekit::Room&, const livekit::LocalTrackPublishedEvent&) override {
    keys_.on_local_track_published();
  }
  void onDisconnected(livekit::Room&, const livekit::DisconnectedEvent&) override { keys_.dispose(); }

 private:
  onesay::rtc::MediaKeyController& keys_;
};

livekit::E2EEOptions e2ee;
e2ee.key_provider_options.shared_key = std::nullopt;
e2ee.key_provider_options.key_ring_size = 16;
e2ee.key_provider_options.ratchet_window_size = 0;
e2ee.key_provider_options.key_derivation_function = livekit::KeyDerivationFunction::HKDF;
room_opts.encryption = e2ee;

auto result = onesay::rtc::connect_livekit_room(room, token_source, room_opts);
const auto& admission = *result.admission;

onesay::rtc::MediaKeyControllerConfig keys_cfg;
keys_cfg.connection_id = admission.connection_id;
keys_cfg.room_id = admission.room_id;
keys_cfg.connection_generation = admission.connection_generation;
keys_cfg.control_client = client;
keys_cfg.sink = std::make_shared<LiveKitMediaKeySink>(room);
keys_cfg.failed = report_media_key_failure;  // your handler: the keys and the call stay
onesay::rtc::MediaKeyController keys(keys_cfg);

MediaKeyEvents key_events(keys);
room.setDelegate(&key_events);
try {
  keys.refresh();
} catch (...) {
  // The join failed: an sdk.rtc_encryption OneSayError, a Control error or any other error.
  room.disconnect();
  room.setDelegate(nullptr);
  throw;
}
// Publish local tracks now. On hangup: room.disconnect(), then room.setDelegate(nullptr)
// before key_events and keys go out of scope.
```

- **Join order:** upstream `livekit::Room` creates its `E2EEManager` inside `connect()`, so call `refresh()` right after `connect_livekit_room` returns and before you publish local tracks. If it throws, disconnect and clear the delegate: the join failed. Any exception from your sink that is not a `OneSayError` reaches you as a non-retryable `sdk.rtc_encryption` `OneSayError`.
- **No polling:** keys change only through LiveKit events: a server rotation notice on topic `onesay.e2ee.rotate` (sent by the server, so it has no sender participant), an encryption error, a track from a publisher without a key, and a reconnect. Background refreshes retry once per delay (1, 2, 4, 8, 16 s); a failure keeps the installed keys and the call, and `failed` is called once.
- **Sender key index:** after installing the local sender's key, the controller activates its key index once; `on_local_track_published()` applies it to frame cryptors created later. Released client-sdk-cpp builds abort the process in `FrameCryptor::setKeyIndex` (client-sdk-cpp issue 311, fixed by client-sdk-cpp pull request 312, which is not released yet), so the sample sink never calls it: it throws an `sdk.rtc_encryption` refusal. With a released client-sdk-cpp, an E2EE connection allowed to publish is refused at `refresh()`, before it publishes; subscribe-only connections work. Define `ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED` (for example `target_compile_definitions(my_app PRIVATE ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED)`) only when you build against a client-sdk-cpp that contains pull request 312.
- **Key provider options:** HKDF with LiveKit's default ratchet salt, a ring of 16, no ratchet window and no shared key match the other OneSay clients in the call: every OneSay SDK derives the same frame key from a media key. client-sdk-cpp has one encryption option, `RoomOptions::encryption`, which also encrypts data packets; the other OneSay SDKs encrypt media only, and a C++ client's data packets are readable only by participants that decrypt data packets.

## 7. Hardware companion QR pairing (RFC 8628)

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

## 8. Backend Standard Webhooks verification (`ServerClient` & `webhooks.hpp`)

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
| `sdk.rtc_encryption` from `MediaKeyController::refresh()` | The media key response does not match this connection or carries no installable key, or LiveKit did not install a key or set the sender key index — disconnect and join again. With a released client-sdk-cpp, every E2EE connection allowed to publish gets this; see the sender key index note in section 6 |

## Next

- [ROS 2 / colcon integration](../ros2/README.md)
- [Examples overview](../examples/README.md)
- [OneSay Developer Portal & API Reference](https://developers.onesay.com)
- [OneSay Go SDK](https://github.com/OneSay-AI/onesay-go-sdk)
- [OneSay Python SDK](https://github.com/OneSay-AI/onesay-python-sdk)
