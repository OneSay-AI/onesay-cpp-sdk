# 更新日志

[English](CHANGELOG.md) | [简体中文](CHANGELOG.zh-CN.md)

## 0.2.3（预览版）

### 变更

- **接口约定协议11和12列为已提供服务**。`kSdkContractProtocol`仍为`5`，默认情况下SDK发出的请求不变。`kCurrentContractProtocol`现在是`12`：如果代码把它传给`contract_protocol`，升级后请求的就是协议12；要继续使用协议10，请传入`10`。
- **`DeviceSummary`可以返回`call_setup`和新增的`last_firmware_update`**。`listDevices`和`getDevice`现在会发送你选定的协议；从协议11起，服务的响应会带上这两个字段。`call_setup`说明设备的设置是否允许它发起语音通话，`last_firmware_update`说明最近一次未成功的固件更新。
- **新增错误码`ErrorCode::DeviceToolRevisionStale`**（`device_tool_revision_stale`，HTTP 409，不可重试）。

## 0.2.2（预览版）

### 修复

- **搭配libcurl 7.85及以上版本并开启`ONESAY_ENABLE_CURL=ON`时，可以正常编译**。传输层原先使用了这些版本标记为弃用的选项，默认编译会因警告而中止；现已改用替代它的选项。更早的libcurl版本不受影响。
- **ROS 2示例的编译命令写明了两个文件夹**。示例在SDK的文件夹里面，`colcon`不会自己找到它。

### 变更

- **快速入门的用户同意示例改为由访客按下触发**。按一次只发一次请求；失败或没有收到答复时显示“未确认”，代码不重发。之前的示例会直接调用授予和撤回方法，如果你照抄过，请检查自己的代码。
- **`ONESAY_WARNINGS_AS_ERRORS`默认关闭**，编译器或依赖库升级后带来的警告不会再中止编译。需要时传入`-DONESAY_WARNINGS_AS_ERRORS=ON`开启。
- **接口约定协议9和10列为已提供服务**。选择协议时可以使用，默认仍为5。
- **`DeviceSummary`新增可选字段`call_setup`**。目前已提供服务的接口约定协议都还不会返回它。

## 0.2.1（预览版）

### 变更

- **`MediaKeyController`取代`E2eeKeyPoller`**。媒体密钥在加入时读取一次（`refresh()`，失败时抛出异常），之后只由LiveKit事件触发刷新：主题为`onesay.e2ee.rotate`的服务端轮换通知（`on_rotation_notice`，用`is_media_key_rotation_packet`过滤）、加密错误、来自未知发布者的音轨与重连（`on_encryption_error`、`on_track_subscribed`、`on_reconnected`），失败后按1、2、4、8、16秒各退避重试一次。移除15秒轮询、`start()` / `stop()`、`poll_interval_ms`、`stats()`、按时间激活发送方密钥以及`derive_hkdf`选项：密钥按签发原样安装，由LiveKit密钥提供器派生帧密钥。`on_local_track_published()`会重新应用当前的发送方密钥索引。

### 修复

- **密钥轮次模型下的E2EE媒体密钥**。从接口协议7开始，服务为每个发布者返回`current_key`，不再返回按纪元划分的`keys`。SDK现在会安装这些密钥（先装接收方，再装本地发送方并激活其密钥索引）；响应中没有可安装的密钥时抛出`sdk.rtc_encryption`错误，而不是什么都不安装却报告成功。
- **sink异常按失败关闭处理，快速入门中的sink不再中止进程**。你的`MediaKeySink`抛出的异常如果不是`OneSayError`，现在会变成不可重试的`sdk.rtc_encryption`类型`OneSayError`（`resource_state_invalid`，消息中不含密钥字节）：`refresh()`抛出它；后台刷新只向`failed`报告一次且不重试，之前会重试五次。sink抛出的`OneSayError`保留自身的可重试性。发送方密钥只有在其密钥索引激活后才算已安装，所以下一次刷新会再次激活它；`on_local_track_published()`把sink的失败报告给`failed`，不再在LiveKit回调中抛出。快速入门中的sink不再调用`FrameCryptor::setKeyIndex`：已发布的client-sdk-cpp构建会在这个调用中中止进程（client-sdk-cpp issue 311，由client-sdk-cpp pull request 312修复）。除非应用定义了`ONESAY_LIVEKIT_SET_KEY_INDEX_FIXED`，示例sink会抛出`sdk.rtc_encryption`拒绝。使用已发布的client-sdk-cpp时，允许发布的E2EE连接会在发布之前、在`refresh()`时被拒绝；只订阅的连接可以正常工作。

## 0.2.0（预览版）

### 变更

- **设备模式默认使用Agent预设`call`**。`onesay::rtc::kDefaultDeviceAgentProfile`现为`call`，即所在环境的实时AI Agent，也是OneSay提供的唯一Agent预设。之前的默认值`voice.realtime.v1`不是Agent预设，所以这类通话不会有Agent加入。对于其他预设，服务会在创建任何内容之前拒绝，返回404 `resource_not_found`（`details.resource`为`agent_profile`）。
- **生成的OpenAPI契约与模型更新至接口协议5–8**。重新生成`generated_spec.hpp`与`generated_models.hpp`，包含已提供服务的接口协议`{5, 6, 7, 8}`、`getRTCMediaKeys`协议声明支持、已发布的Agent预设错误码与授权，以及基于轮次的`RtcMediaKeysResource`（`key_model`、`current_key`、可选`keys`与`expires_at`）DTO更新。
- **基于轮次的E2EE解析、安全清零与`0.2.0` CMake/ROS 2清单版本标记**。更新`json.cpp`与`e2ee.cpp`以解析`key_model` / `current_key`、兼容可选`keys`列表并通过`ScopedResourceKeysZeroizer`安全清零`current_key`材料；导出的`CMakeLists.txt`与ROS 2 `package.xml`清单已标记版本`0.2.0`。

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
