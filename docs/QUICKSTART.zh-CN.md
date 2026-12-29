# 快速入门：C++17 AI Agent通话、硬件配对与ROS 2接入

[English](QUICKSTART.md) | [简体中文](QUICKSTART.zh-CN.md)

使用CMake（或ROS 2 `colcon`）构建OneSay C++ SDK，通过未修改的`livekit::Room`接入OneSay AI Agent语音通话，保持端到端加密媒体密钥最新，同步访客内容同意，在后端服务校验Standard Webhooks签名，并通过RFC 8628二维码配对OneSay OS硬件设备。

## 准备工作

- 支持C++17的编译器（GCC 9+、Clang 11+或MSVC 2019+）与CMake 3.16+。
- 生产HTTPS传输：`libcurl`（`-DONESAY_ENABLE_CURL=ON`）或自定义`onesay::control::HttpTransport`。
- 实时WebRTC音视频：未修改上游[`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp)。
- OneSay账号和项目。默认连接`OneSayEnvironment::production()`（`https://api.onesay.com`）；连接其他地域节点时传入`OneSayEnvironment::custom(url)`。
- 访客AI Agent通话：由后端或通话链接签发的43位`join_secret`。
- 已认证房间与硬件配对：由`token_provider`返回的短期用户Bearer Token（`ControlClient`严禁传入`osp_*`服务端密钥）。

## 1. 构建并运行单元测试

```bash
cmake -S . -B build -DONESAY_BUILD_TESTS=ON -DONESAY_BUILD_EXAMPLES=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

开启`CurlHttpTransport`以支持生产HTTPS：

```bash
cmake -S . -B build -DONESAY_ENABLE_CURL=ON -DONESAY_BUILD_TESTS=ON
cmake --build build --parallel
```

## 2. 使用`livekit::Room`加入访客AI Agent通话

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

`connect_livekit_room`调用`token_source->fetch()`，随后直接调用上游`room.connect(mat.server_url, mat.participant_token, room_opts)`（不加外层超时包装），并在返回或异常时立即安全清零`mat.participant_token`。对接未修改`livekit/client-sdk-cpp`时请始终使用传入`livekit::RoomOptions`的3参数重载，并将`livekit::Room`的构造与析构置于`livekit::initialize()`与`livekit::shutdown()`之间。`room`上的所有上游音频、视频、数据、文本/字节流与RPC接口继续由你的应用直接掌控。

## 3. 观察与更新访客内容同意

```cpp
auto state_machine = std::make_shared<onesay::rtc::ConsentStateMachine>();
onesay::rtc::ConsentObserver observer(state_machine, token_source);

// 直接转发标准LiveKit RoomDelegate小驼峰回调
// （onConnectionStateChanged、onReconnecting、onReconnected、onParticipantAttributesChanged）：
observer.on_connected(local_participant_attributes);
observer.on_reconnecting(); // 保证零副作用
observer.on_reconnected(local_participant_attributes);
observer.on_participant_attributes_changed(
    participant_identity,
    local_identity,
    participant_attributes,
    changed_attributes);

// 由访客自己按下，按一次只发一次请求；失败时告诉访客，代码不重发。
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

**只有访客自己按下，才能给出或撤回用户同意。** 授予和撤回方法只能在访客按下按钮的处理函数里调用，不能在加入、重连、定时器或后台调用。按一次只发一次请求。请求失败或没有收到答复时，告诉访客尚未确认，由访客再按一次；即使错误标记为可重试，也不要用代码自动重发。收到确认之前，状态应显示为“未确认”，不要显示为“未同意”，因为请求可能已经生效。只有撤回请求成功后，才能显示已撤回。

## 4. 干净结束通话

先等访客挂断，再摘掉按钮上的处理函数（它们引用了`observer`），然后断开连接并析构`livekit::Room`，随后立即安全清零内存中的席位凭据并调用`livekit::shutdown()`；下一次通话请分配新的`TokenSource`与`livekit::Room`：

```cpp
  // 由你的应用实现：访客挂断后返回。
  wait_for_hang_up();
  // 你的on_press(nullptr)必须等正在运行的处理函数结束后才能返回：本作用域结束后，不能再有按下事件用到observer。
  allow_button.on_press(nullptr);
  withdraw_button.on_press(nullptr);
  room.disconnect();
}
token_source->clear_secrets();
livekit::shutdown();
```

如需查询OneSay服务端业务终止原因（如`budget_exceeded`或`consent_revoked`），请在`room.disconnect()`之后调用`onesay::rtc::fetch_call_end_reason`——切勿在通话进行中轮询。

## 5. 已认证房间与设备发起通话

### 已认证房间（`POST /v1/rtc/connections`）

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

HTTP `202`房间准备响应会自动使用有界`<base_key>:ready-<n>`幂等键重试（休眠前预先校验255字节长度上限）。

### 设备发起机器人通话（`POST /v1/devices/{device_id}/agent-calls`）

```cpp
onesay::rtc::DeviceTokenSourceConfig dev_cfg;
dev_cfg.device_id = device_id;
dev_cfg.device_token_provider = []() { return fetch_short_lived_device_token(); };

auto token_source = onesay::rtc::TokenSource::create_device(dev_cfg);
auto result = onesay::rtc::connect_livekit_room(room, token_source, room_opts);
```

设备主体请求会自动省略`OneSay-Registry-Digest`。完整ROS 2 `rclcpp`节点结构请参考[`examples/ros2_voice_node/README.md`](../examples/ros2_voice_node/README.md)。

## 6. 端到端加密媒体密钥

准入结果中的`capabilities.e2ee`为真时，以按参与者分配密钥的模式开启LiveKit E2EE，再由`onesay::rtc::MediaKeyController`保持密钥最新。OneSay为每个发布者的每个密钥轮次签发一个32字节密钥，放在密钥环槽位`key_generation % 16`；LiveKit用HKDF从中派生帧密钥。

```cpp
// 通过房间上游的livekit::E2EEManager安装密钥。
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
    // 只有client-sdk-cpp包含client-sdk-cpp pull request 312时才定义它。
    auto manager = room_.e2eeManager().lock();
    if (!manager) throw std::runtime_error("LiveKit E2EE is not enabled");
    for (auto& cryptor : manager->frameCryptors()) {
      if (cryptor.participantIdentity() == identity) cryptor.setKeyIndex(key_index);
    }
#else
    // 已发布的client-sdk-cpp会在FrameCryptor::setKeyIndex中中止进程：改为拒绝。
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

// 转发密钥依赖的上游RoomDelegate事件（一个房间只有一个delegate：
// 如果你已经有delegate，把这些重写加到你的delegate里）。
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
keys_cfg.failed = report_media_key_failure;  // 你的处理函数：密钥和通话都保留
onesay::rtc::MediaKeyController keys(keys_cfg);

MediaKeyEvents key_events(keys);
room.setDelegate(&key_events);
try {
  keys.refresh();
} catch (...) {
  // 加入失败：sdk.rtc_encryption类型的OneSayError、中枢API错误或其他任何错误。
  room.disconnect();
  room.setDelegate(nullptr);
  throw;
}
// 现在发布本地音轨。挂断时先room.disconnect()，再room.setDelegate(nullptr)，
// 然后key_events和keys才能离开作用域。
```

- **加入顺序：** 上游`livekit::Room`在`connect()`中创建`E2EEManager`，所以要在`connect_livekit_room`返回后、发布本地音轨前立即调用`refresh()`。它抛出异常时断开连接并清除delegate：这次加入失败。你的sink抛出的异常如果不是`OneSayError`，会变成不可重试的`sdk.rtc_encryption`类型`OneSayError`。
- **不轮询：** 密钥只随LiveKit事件变化：主题为`onesay.e2ee.rotate`的服务端轮换通知（由服务端发送，因此没有发送方参与者）、加密错误、来自尚无密钥的发布者的音轨，以及重连。后台刷新失败后按1、2、4、8、16秒各重试一次；失败时保留已安装的密钥和通话，`failed`只调用一次。
- **发送方密钥索引：** 安装本地发送方密钥后，控制器激活一次它的密钥索引；`on_local_track_published()`把它应用到之后创建的帧加密器上。已发布的client-sdk-cpp构建会在`FrameCryptor::setKeyIndex`中中止进程（client-sdk-cpp issue 311，由尚未发布的client-sdk-cpp pull request 312修复），所以示例sink从不调用它，而是抛出`sdk.rtc_encryption`拒绝。使用已发布的client-sdk-cpp时，允许发布的E2EE连接会在发布之前、在`refresh()`时被拒绝；只订阅的连接可以正常工作。只有你构建所用的client-sdk-cpp包含pull request 312时，才定义`ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED`（例如`target_compile_definitions(my_app PRIVATE ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED)`）。
- **密钥提供器选项：** HKDF（沿用LiveKit默认的棘轮盐值）、16槽密钥环、不设ratchet窗口、不用共享密钥，与通话中其他OneSay客户端一致：所有OneSay SDK从同一个媒体密钥派生出相同的帧密钥。client-sdk-cpp只有一个加密选项`RoomOptions::encryption`，它还会加密数据包；其他OneSay SDK只加密媒体，C++客户端发出的数据包只有能解密数据包的参与者才能读取。

## 7. 硬件伴侣二维码配对（RFC 8628）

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

## 8. 后端Standard Webhooks验签（`ServerClient`与`webhooks.hpp`）

```cpp
onesay::control::WebhookVerifyOptions opts;
opts.tolerance_secs = 300;
auto event = onesay::control::parse_webhook_event(
    inbound_headers,
    raw_body,
    std::vector<std::string>{active_whsec, previous_whsec},
    opts);
```

## 常见问题

| 错误 / 现象 | 含义与处理 |
| --- | --- |
| `sdk.forbidden_server_credential` | 向`ControlClient`传入了`osp_*`服务端密钥——请提供短期Bearer Token，或在受信任后端使用`ServerClient` |
| `sdk.redirect_refused` | 传输层拒绝了HTTP 3xx重定向——请核对`OneSayEnvironment`基础URL配置 |
| `sdk.response_too_large` | 响应超过`1 MiB`（中枢）或`64 KiB`（RTC/访客）流式限长 |
| `sdk.rtc_room_preparing` | 房间准备未完成或委托请求返回HTTP 202——请发起新的带同意绑定的重试 |
| 调用`clear_secrets()`后返回`sdk.request_cancelled` | 符合预期——每次新通话请创建新的`TokenSource` |
| `MediaKeyController::refresh()`抛出`sdk.rtc_encryption` | 媒体密钥响应与当前连接不符或没有可安装的密钥，或LiveKit没有安装密钥、没有设置发送方密钥索引——断开连接后重新加入。使用已发布的client-sdk-cpp时，每个允许发布的E2EE连接都会遇到它，见第6节的发送方密钥索引说明 |

## 下一步

- [ROS 2 / colcon集成说明（英文）](../ros2/README.md)
- [示例总览（英文）](../examples/README.md)
- [OneSay开发者文档与API参考](https://developers.onesay.com/zh-CN/)
- [OneSay Go SDK](https://github.com/OneSay-AI/onesay-go-sdk)
- [OneSay Python SDK](https://github.com/OneSay-AI/onesay-python-sdk)
