# Security

## Reporting a vulnerability

Report it privately to `security@onesay.com`. Please do not open a public issue.

Include the SDK version, your C++ compiler and CMake / ROS 2 versions, your target OS, the steps to reproduce, and the impact. Do not send credentials, join secrets, or access tokens. OneSay acknowledges receipt within 3 working days.

## Supported versions

During the preview, security fixes go to the latest published version only.

| Version | Security fixes |
| --- | --- |
| Latest published version | Yes |
| Earlier versions | No |

## What this SDK assumes

- **Public and embedded clients are untrusted.** Anything in a desktop, robotics, or companion binary can be inspected and modified. Every authorization is checked on OneSay's servers, also for a client that bypasses this SDK.
- **Separate client tokens from server keys.** Public and embedded apps must use `ControlClient` with short-lived bearer tokens (`osp_*` keys are strictly rejected). Only trusted backend services should use `ServerClient`.
- **Zeroize call secrets on hangup.** Call `token_source->clear_secrets()` when a call ends and allocate a fresh `TokenSource` for the next call.
- **Enforce TLS and redirect hygiene.** Custom `HttpTransport` implementations must permit `http`/`https` schemes only, refuse 3xx redirects, validate TLS certificates, and bound response sizes (`1 MiB` Control / `64 KiB` RTC & Guest).
- **Treat logs with care.** Do not log tokens, join secrets, rejoin secrets, webhook signing keys, E2EE media keys, or user content.

## Dependencies

The core `onesay_control` and `onesay_rtc` libraries have zero external hard dependencies. Optional production packages (`libcurl`, `livekit/client-sdk-cpp`, and `rclcpp` for the ROS 2 example) are listed in `THIRD_PARTY_NOTICES.md`. If you find a problem that you believe lies in a dependency, report it to OneSay as above; you may also report it to its maintainers.

## Your responsibilities

Your backend's credential issuing, TLS trust-store configuration, local secret storage, OS permissions, and your users' data are yours.
