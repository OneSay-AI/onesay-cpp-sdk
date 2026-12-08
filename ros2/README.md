# ROS 2 Integration (`ament_cmake` / `colcon`)

`onesay_sdk` is a pure ISO C++17 CMake package with zero mandatory external dependencies so it integrates directly into ROS 2 Humble, Iron, and Jazzy workspaces via `colcon`.

## Building `onesay_sdk` inside a `colcon` workspace

Copy `ros2/package.xml` to the root of your checked-out `onesay-cpp-sdk` directory inside `src/onesay_sdk/` (keeping `CMakeLists.txt` at the package root), then build with `colcon`:

```bash
cp src/onesay_sdk/ros2/package.xml src/onesay_sdk/package.xml
colcon build --packages-select onesay_sdk --cmake-args -DONESAY_ENABLE_CURL=ON
```

## Consuming `onesay_sdk` from an `ament_cmake` ROS 2 node

1. Add `<depend>onesay_sdk</depend>` to your node's `package.xml`.
2. In your node's `CMakeLists.txt`:

```cmake
find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(onesay_sdk REQUIRED)

add_executable(my_voice_node src/my_voice_node.cpp)
target_link_libraries(my_voice_node PRIVATE onesay::sdk)
ament_target_dependencies(my_voice_node rclcpp)
```

3. Compose directly with unmodified upstream `livekit::Room` from [`livekit/client-sdk-cpp`](https://github.com/livekit/client-sdk-cpp) inside `livekit::initialize()` / `livekit::shutdown()` using 3-argument `onesay::rtc::connect_livekit_room(room, token_source, room_options)` and `room.disconnect()` — see [`examples/ros2_voice_node`](../examples/ros2_voice_node/README.md).
