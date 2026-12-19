<picture><source media="(prefers-color-scheme: dark) and (max-width: 600px)" srcset="assets/banner-dark-640.png"><source media="(prefers-color-scheme: light) and (max-width: 600px)" srcset="assets/banner-light-640.png"><source media="(prefers-color-scheme: dark)" srcset="assets/banner-dark-1280.png"><img alt="OneSay C++ SDK：面向C++17、Linux、Windows与ROS 2的实时语音" src="assets/banner-light-1280.png" width="100%"></picture>

# OneSay C++ SDK

为C++17原生桌面、嵌入式Linux、Windows及ROS 2机器人应用接入OneSay实时语音、中枢API、Webhook验签与RFC 8628硬件伴侣配对：核心库零外部强依赖、基于OpenAPI生成契约，并通过透明加入前`TokenSource`直接组合未修改上游[`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp)。

**预览版** · C++17 · CMake 3.16+ / ROS 2 `colcon` · [English](README.md) | [简体中文](README.zh-CN.md)

> 预览期间API可能变化。

## 功能

| 能力 | 说明 |
| --- | --- |
| LiveKit原生组合 | `onesay::rtc::TokenSource`与`connect_livekit_room(room, token_source, options)`直接将OneSay加入前凭据交给未修改上游`livekit::Room::connect(url, token, options)`，不封装也不隐藏原生媒体API |
| 加入前准入模式 | 支持访客通话链接（`POST /v1/agent-calls/join`，内置安全清零内存`rejoin_secret`轮换）、已认证房间准入（`POST /v1/rtc/connections`，内置HTTP 202 `:ready-<n>`轮询）及设备发起通话（`POST /v1/devices/{device_id}/agent-calls`，零`OneSay-Registry-Digest`） |
| 核心库零第三方强依赖 | 纯C++17标准库实现RFC 6234 SHA-256、RFC 2104 HMAC-SHA256、RFC 5869 HKDF-SHA256、恒定时间比较、`volatile`安全内存清零、RFC 8259 JSON及规范JSON，在`-std=c++17 -Wall -Wextra -Werror -pedantic`下零警告编译 |
| 可插拔HTTP传输层 | 有界`HttpTransport`抽象（中枢`1 MiB` / RTC与访客`64 KiB`流式限长、拒绝3xx重定向、仅允许`http`/`https`），内置跨平台WinSock2/POSIX回环传输与可选`CurlHttpTransport`（`-DONESAY_ENABLE_CURL=ON`） |
| 访客内容同意 | 线程安全单调`(state, epoch)`状态机`ConsentStateMachine`、非侵入式`ConsentObserver`（`on_reconnecting()`零副作用）以及访客授予/撤回接口 |
| 端到端加密媒体密钥 | `MediaKeyController`在加入时读取一次连接的媒体密钥，通过LiveKit密钥提供器安装（先装其他参与者的密钥，再装本地发送方密钥并激活其密钥索引）；之后只在LiveKit数据通道收到服务端轮换通知、出现加密错误、订阅到未知发布者的音轨或重连时刷新。不轮询；每次安装后立即清零密钥缓冲。使用已发布的client-sdk-cpp时，允许发布的E2EE连接会在加入时被拒绝（见快速入门）；只订阅的连接可以正常工作 |
| 硬件配对与Webhook | RFC 8628二维码URL解析（`parse_pairing_qr_url`）、Crockford Base32归一化与零密钥响应守卫；Standard Webhooks恒定时间HMAC-SHA256验签、多密钥轮换与防重放时间窗校验 |
| ROS 2友好 | 支持CMake `add_subdirectory`、`find_package(onesay_sdk)`及`ros2/package.xml` / `colcon build`，并附带完整ROS 2语音节点示例`examples/ros2_voice_node/` |

## 架构

| 构建目标 | 命名空间 | 职责 |
| --- | --- | --- |
| `onesay_control`（`onesay::control`） | `onesay::control` | OpenAPI生成契约与DTO、`ControlClient`（严格拒绝`osp_*`）、独立`ServerClient`（允许`osp_*`）、密码原语、RFC 8259 JSON、规范JSON与同意摘要、`AuthorityRevision`、`Idempotency-Key`、硬件配对、Standard Webhooks及`HttpTransport` |
| `onesay_rtc`（`onesay::rtc`） | `onesay::rtc` | `TokenSource`（访客/认证/设备）、单调`ConsentStateMachine`与`ConsentObserver`、管理E2EE媒体密钥的`MediaKeyController`、断线后`fetch_call_end_reason`以及透明`connect_livekit_room`桥接 |
| `onesay_sdk`（`onesay::sdk`） | 聚合目标 | 聚合`onesay::control`与`onesay::rtc`的INTERFACE目标，统一包含`#include "onesay/onesay.hpp"` |

## 环境要求

- **C++17编译器：** GCC 9+、Clang 11+或MSVC 2019+（支持`-std=c++17`，严格`-Wall -Wextra -Werror -pedantic`零警告）。
- **CMake 3.16或更高版本**（或ROS 2 Humble / Jazzy `colcon`）。
- **可选生产TLS传输：** `libcurl`（`-DONESAY_ENABLE_CURL=ON`）或自定义`onesay::control::HttpTransport`实现。
- **可选实时WebRTC客户端：** 由业务应用直接组合未修改上游[`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp)。
- **OneSay账号和项目。** 默认连接`OneSayEnvironment::production()`（`https://api.onesay.com`）。如需连接其他地域节点，请传入`OneSayEnvironment::custom(url)`；实时媒体地址由加入前准入响应动态下发。

## 安装

### CMake `add_subdirectory` / `FetchContent`

```bash
git clone --branch v0.2.1 https://github.com/OneSay-AI/onesay-cpp-sdk.git third_party/onesay-cpp-sdk
```

```cmake
add_subdirectory(third_party/onesay-cpp-sdk)
target_link_libraries(my_app PRIVATE onesay::sdk)
```

启用libcurl用于生产HTTPS传输：

```bash
cmake -S . -B build -DONESAY_ENABLE_CURL=ON -DONESAY_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### 已安装包（`find_package`）或ROS 2 `colcon`

```cmake
find_package(onesay_sdk REQUIRED)
target_link_libraries(my_robot_node PRIVATE onesay_sdk::onesay_sdk)
```

ROS 2工作空间集成请阅读[`ros2/README.md`](ros2/README.md)与[`examples/ros2_voice_node/README.md`](examples/ros2_voice_node/README.md)。

## 快速入门

### 使用未修改`livekit::Room`加入访客AI Agent通话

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

  // 业务方直接持有room；挂断时先断开连接，在room析构后再调用livekit::shutdown()：
  room.disconnect();
}
token_source->clear_secrets();
livekit::shutdown();
```

### 硬件伴侣二维码配对（RFC 8628）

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

关键说明：

- **默认环境：** `OneSayEnvironment::production()`默认连接`https://api.onesay.com`。连接其他地域节点时传入`OneSayEnvironment::custom(url)`。
- **客户端短期令牌与服务端密钥隔离：** 公开客户端与嵌入式应用使用`ControlClient`，构造时与每次`token_provider`回调均严格拒绝`osp_*`密钥；受信任后端服务使用独立的`ServerClient`。
- **服务端权威校验JWT过期：** SDK不在本地拿系统时钟比对JWT `exp`，避免嵌入式或机器人时钟偏差导致误拒。
- **音频控制权：** SDK不触碰PortAudio、ALSA、PulseAudio、WASAPI或CoreAudio底层单件；标准`livekit::Room`与业务应用独占音频设备管理。

包含已认证房间、设备发起通话、端到端加密媒体密钥、访客内容同意、Webhook验签与ROS 2节点的完整教程请阅读[快速入门](docs/QUICKSTART.zh-CN.md)。

## 示例

| 示例 | 说明 |
| --- | --- |
| [`examples/voice_agent_quickstart.cpp`](examples/README.md) | 可直接编译运行的访客语音通话示例，演示`connect_livekit_room`、单调`ConsentObserver`与RFC 8628硬件配对 |
| [`examples/ros2_voice_node`](examples/ros2_voice_node/README.md) | ROS 2（`rclcpp`）机器人语音节点参考实现，组合`TokenSource::create_device`、`ConsentObserver`与标准`livekit::Room` |

## 文档

- [快速入门：C++17 AI Agent通话、硬件配对与ROS 2接入](docs/QUICKSTART.zh-CN.md)
- [ROS 2 / colcon集成说明（英文）](ros2/README.md)
- [示例总览（英文）](examples/README.md)
- [OneSay开发者文档与API参考](https://developers.onesay.com/zh-CN/)
- [更新日志](CHANGELOG.zh-CN.md)

## 安全

请假定客户端二进制、机器人设备、协议及设备端处理的连接材料均可被不受信任的客户端观察和复现。客户端内的检查不授予任何权限，所有鉴权、用户同意、委托与额度检查均由OneSay服务端统一执行。

切勿在客户端应用中嵌入`osp_*`服务端密钥，也不要在日志中输出真实凭据或席位密钥。

报告安全漏洞请见[SECURITY.zh-CN.md](SECURITY.zh-CN.md)。

## 参与贡献

请见[CONTRIBUTING.zh-CN.md](CONTRIBUTING.zh-CN.md)。

## 联系方式

- SDK咨询：`sdk@onesay.com`
- 安全报告：`security@onesay.com`（见[SECURITY.zh-CN.md](SECURITY.zh-CN.md)）

## 许可证

OneSay自身源代码采用Apache License 2.0，详见[LICENSE](LICENSE)与[NOTICE](NOTICE)。

可选第三方软件包保留各自许可证（包括`livekit/client-sdk-cpp`与`libcurl`），列于[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
