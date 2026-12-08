# 更新日志

[English](CHANGELOG.md) | [简体中文](CHANGELOG.zh-CN.md)

## 0.1.0（预览版）

OneSay C++ SDK（`onesay_sdk`）首个预览版本。0.x期间API可能变化。

### 新增

- **`onesay_control`（`onesay::control`）：** 确定性OpenAPI生成契约与完整类型C++17 DTO、线程安全`ControlClient`（严格拒绝`osp_*`服务端密钥）与独立`ServerClient`、零外部依赖RFC 6234 SHA-256 / RFC 2104 HMAC-SHA256 / RFC 5869 HKDF-SHA256 / 恒定时间比较 / `volatile`安全内存清零、严格RFC 8259 JSON解析器与规范JSON / SHA-256同意摘要引擎、`AuthorityRevision`、`Idempotency-Key`校验与生成、RFC 8628硬件配对（`parse_pairing_qr_url`、`lookup_device_pairing`、`claim_device_pairing`、`list_my_devices`及零密钥响应守卫）、支持多密钥轮换与防重放时间窗的Standard Webhooks HMAC-SHA256验签，以及可插拔`HttpTransport`（跨平台WinSock2/POSIX `LoopbackHttpTransport`与可选`CurlHttpTransport`）。
- **`onesay_rtc`（`onesay::rtc`）：** 线程安全加入前`TokenSource`，覆盖访客模式（安全清零内存`rejoin_secret`轮换与竞态安全`clear_secrets()`）、已认证模式（HTTP 202 `:ready-<n>`轮询与委托守卫）及设备模式（零`OneSay-Registry-Digest`）；单调`(state, epoch)` `ConsentStateMachine`与非侵入式`ConsentObserver`；可选15秒轮询`E2eeKeyPoller`（先装未来epoch再装active epoch与HKDF-SHA256派生）；断线后`fetch_call_end_reason`；以及对接未修改`livekit::Room`的透明组合辅助函数`connect_livekit_room`。
- **CMake与ROS 2打包：** 支持标准CMake `find_package(onesay_sdk)` / `add_subdirectory`、`colcon`工作空间`ros2/package.xml`、可直接运行的`examples/voice_agent_quickstart.cpp`以及`examples/ros2_voice_node/`示例。

### 已知限制

- 生产HTTPS通信需要开启`-DONESAY_ENABLE_CURL=ON`（链接`libcurl`）或注入自定义TLS `HttpTransport`实现；默认零依赖`LoopbackHttpTransport`仅用于本机回环`http://`通信。
- 实时音视频推拉流需由宿主应用链接未修改上游`livekit/client-sdk-cpp`，并将`livekit::Room`实例传入`connect_livekit_room`。
