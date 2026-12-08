# OneSay C++17 Examples

| Example | Description |
| --- | --- |
| [`voice_agent_quickstart.cpp`](voice_agent_quickstart.cpp) | Pre-join Guest `TokenSource`, transparent `connect_livekit_room` composition with unmodified `livekit::Room`, `ConsentObserver`, and RFC 8628 hardware pairing URL parsing |
| [`ros2_voice_node`](ros2_voice_node/README.md) | ROS 2 Humble / Jazzy `rclcpp` voice node demonstrating OneSay Control API + unmodified `livekit::Room` composition without audio-driver conflicts |

## Running the offline quickstart build

```bash
cmake -S .. -B ../build -DONESAY_BUILD_EXAMPLES=ON
cmake --build ../build --target onesay_voice_agent_quickstart onesay_ros2_voice_node_demo
../build/onesay_voice_agent_quickstart
../build/onesay_ros2_voice_node_demo
```
