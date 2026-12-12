# 更新日志

[English](CHANGELOG.md) | [简体中文](CHANGELOG.zh-CN.md)

## 0.2.0（预览版）

### 变更

- **设备模式默认使用Agent预设`call`**。`onesay::rtc::kDefaultDeviceAgentProfile`现为`call`，即所在环境的实时AI Agent，也是OneSay提供的唯一Agent预设。之前的默认值`voice.realtime.v1`不是Agent预设，所以这类通话不会有Agent加入。对于其他预设，服务会在创建任何内容之前拒绝，返回404 `resource_not_found`（`details.resource`为`agent_profile`）。
- **生成的OpenAPI契约与模型更新至接口协议5–8**。重新生成`generated_spec.hpp`与`generated_models.hpp`，包含已提供服务的接口协议`{5, 6, 7, 8}`、`getRTCMediaKeys`协议声明支持、已发布的Agent预设错误码与授权，以及基于代次的`RtcMediaKeysResource`（`key_model`、`current_key`、可选`keys`与`expires_at`）DTO更新。
- **基于代次的E2EE解析、安全清零与`0.2.0` CMake/ROS 2清单版本标记**。更新`json.cpp`与`e2ee.cpp`以解析`key_model` / `current_key`、兼容可选`keys`列表并通过`ScopedResourceKeysZeroizer`安全清零`current_key`材料；导出的`CMakeLists.txt`与ROS 2 `package.xml`清单已标记版本`0.2.0`。

### 修复

- **控制客户端单元测试夹具生命周期**。修复`tests/test_control_client.cpp`中的对象生命周期问题。

## 0.1.0（预览版）

OneSay C++ SDK（`onesay_sdk`）首个预览版本。0.x期间API可能变化。

### 新增

- **`onesay_control`（`onesay::control`）：** 确定性OpenAPI生成契约与完整类型C++17 DTO、线程安全`ControlClient`（严格拒绝`osp_*`服务端密钥）与独立`ServerClient`、零外部依赖RFC 6234 SHA-256 / RFC 2104 HMAC-SHA256 / RFC 5869 HKDF-SHA256 / 恒定时间比较 / `volatile`安全内存清零、严格RFC 8259 JSON解析器与规范JSON / SHA-256同意摘要引擎、`AuthorityRevision`、`Idempotency-Key`校验与生成、RFC 8628硬件配对（`parse_pairing_qr_url`、`lookup_device_pairing`、`claim_device_pairing`、`list_my_devices`及零密钥响应守卫）、支持多密钥轮换与防重放时间窗的Standard Webhooks HMAC-SHA256验签，以及可插拔`HttpTransport`（跨平台WinSock2/POSIX `LoopbackHttpTransport`与可选`CurlHttpTransport`）。
- **`onesay_rtc`（`onesay::rtc`）：** 线程安全加入前`TokenSource`，覆盖访客模式（安全清零内存`rejoin_secret`轮换与竞态安全`clear_secrets()`）、已认证模式（HTTP 202 `:ready-<n>`轮询与委托守卫）及设备模式（零`OneSay-Registry-Digest`）；单调`(state, epoch)` `ConsentStateMachine`与非侵入式`ConsentObserver`；可选15秒轮询`E2eeKeyPoller`（先装未来epoch再装active epoch与HKDF-SHA256派生）；断线后`fetch_call_end_reason`；以及对接未修改`livekit::Room`的透明组合辅助函数`connect_livekit_room`。
- **CMake与ROS 2打包：** 支持标准CMake `find_package(onesay_sdk)` / `add_subdirectory`、`colcon`工作空间`ros2/package.xml`、可直接运行的`examples/voice_agent_quickstart.cpp`以及`examples/ros2_voice_node/`示例。

### 已知限制

- 生产HTTPS通信需要开启`-DONESAY_ENABLE_CURL=ON`（链接`libcurl`）或注入自定义TLS `HttpTransport`实现；默认零依赖`LoopbackHttpTransport`仅用于本机回环`http://`通信。
- 实时音视频推拉流需由宿主应用链接未修改上游`livekit/client-sdk-cpp`，并将`livekit::Room`实例传入`connect_livekit_room`。
