# 快速入门：C++17 AI Agent通话、硬件配对与ROS 2接入

[English](QUICKSTART.md) | [简体中文](QUICKSTART.zh-CN.md)

使用CMake（或ROS 2 `colcon`）构建OneSay C++ SDK，通过未修改的`livekit::Room`接入OneSay AI Agent语音通话，同步访客内容同意，在后端服务校验Standard Webhooks签名，并通过RFC 8628二维码配对OneSay OS硬件设备。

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

// 使用访客TokenSource内存席位凭据授予或撤回内容同意：
observer.grant_visitor_consent("2026-12-08");
observer.withdraw_visitor_consent();
```

## 4. 干净结束通话

先断开连接并析构`livekit::Room`，随后立即安全清零内存中的席位凭据并调用`livekit::shutdown()`；下一次通话请分配新的`TokenSource`与`livekit::Room`：

```cpp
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

## 6. 硬件伴侣二维码配对（RFC 8628）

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

## 7. 后端Standard Webhooks验签（`ServerClient`与`webhooks.hpp`）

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

## 下一步

- [ROS 2 / colcon集成说明（英文）](../ros2/README.md)
- [示例总览（英文）](../examples/README.md)
- [OneSay开发者文档与API参考](https://developers.onesay.com/zh-CN/)
- [OneSay Go SDK](https://github.com/OneSay-AI/onesay-go-sdk)
- [OneSay Python SDK](https://github.com/OneSay-AI/onesay-python-sdk)
