# 安全

## 报告漏洞

请私下发送到`security@onesay.com`，不要提交公开的issue。

请写明SDK版本、C++编译器与CMake / ROS 2版本、目标操作系统、复现步骤和影响。不要发送凭据、join secret或访问令牌。OneSay会在3个工作日内确认收到。

## 支持的版本

预览期间，安全修复只提供给最新发布的版本。

| 版本 | 安全修复 |
| --- | --- |
| 最新发布的版本 | 提供 |
| 更早的版本 | 不提供 |

## 本SDK的安全前提

- **公开客户端与嵌入式设备不可信。** 桌面应用、机器人固件或伴侣二进制中的任何内容都可能被检查和修改。所有授权都在OneSay服务器端检查，对绕过本SDK的客户端也一样。
- **严格隔离客户端令牌与服务端密钥。** 公开与嵌入式应用必须使用`ControlClient`配合短期Bearer Token（严拒`osp_*`密钥）；仅受信任的后端服务使用`ServerClient`。
- **挂断时安全清零通话凭据。** 通话结束时请调用`token_source->clear_secrets()`，并为下一次通话创建新的`TokenSource`。
- **坚持TLS与防重定向要求。** 自定义`HttpTransport`必须仅允许`http`/`https`协议、拒绝3xx重定向、校验TLS证书并限制响应体长度（中枢`1 MiB` / RTC与访客`64 KiB`）。
- **谨慎对待日志。** 不要记录令牌、join secret、rejoin secret、Webhook签名密钥、E2EE媒体密钥或用户内容。

## 依赖

核心库`onesay_control`与`onesay_rtc`零第三方强依赖。可选生产包（`libcurl`、`livekit/client-sdk-cpp`以及ROS 2示例所用的`rclcpp`）列于`THIRD_PARTY_NOTICES.md`。如果你认为问题出在某个依赖中，请按上述方式告诉OneSay，也可以向其维护者报告。

## 你的责任

后端凭据签发、TLS信任链配置、本地密钥存储、系统权限管理及用户数据由你负责。
