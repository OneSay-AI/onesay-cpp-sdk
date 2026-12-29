# ROS 2 Voice Node Reference Example

This example shows how to integrate `onesay_sdk` into a ROS 2 Humble, Iron, or Jazzy `ament_cmake` package while composing unmodified upstream `livekit::Room` from [`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp).

## Key design points

- **Direct `livekit::Room` ownership:** `livekit::Room` is owned directly by the node executable and connected via `onesay::rtc::connect_livekit_room(room, token_source, options)` with zero wrapper classes and zero outer connect timeouts.
- **Zero OS audio hijacking:** LiveKit C++ owns audio capture and playback; OneSay code never touches PortAudio, ALSA, PulseAudio, or CoreAudio.
- **Zero `OneSay-Registry-Digest` on device calls:** Mode C `TokenSource::create_device` automatically omits `OneSay-Registry-Digest` and handles HTTP 202 room preparation retries.
- **ROS 2 topic publication:** `OneSayVoiceTelemetryNode` publishes monotonic visitor content consent updates on `onesay/consent_state`.

## Building in a ROS 2 `colcon` workspace

Run these commands in the root of your workspace, with the SDK checked out in `src/onesay_sdk`. The example lies inside the SDK's folder, so name both folders:

```bash
cp src/onesay_sdk/ros2/package.xml src/onesay_sdk/package.xml
colcon build --paths src/onesay_sdk src/onesay_sdk/examples/ros2_voice_node \
  --packages-select onesay_sdk onesay_ros2_voice_node \
  --cmake-args -DONESAY_ENABLE_CURL=ON
source install/setup.bash
ONESAY_DEVICE_TOKEN="<short-lived-device-token>" ros2 run onesay_ros2_voice_node onesay_voice_node
```
