# Third-party notices

This SDK's own source is licensed under Apache-2.0; see `LICENSE`. Its core libraries (`onesay_control` and `onesay_rtc`) require only the C++17 standard library and OS sockets/CSPRNG APIs, and include no vendored third-party source code. Applications that link optional transport, realtime media, or robotics packages resolve those upstream packages under their own licenses and must keep their notices.

| Package | Version | License | Source |
| --- | --- | --- | --- |
| `livekit/client-sdk-cpp` (optional upstream realtime peer, composed directly via `connect_livekit_room`) | >= 0.3.0 | Apache-2.0 | https://github.com/livekit/client-sdk-cpp |
| `curl/curl` (`libcurl`, optional production HTTPS transport via `-DONESAY_ENABLE_CURL=ON`) | >= 7.68.0 | curl (MIT/X-derivate) | https://github.com/curl/curl |
| `ros2/rclcpp` (optional, ROS 2 voice node example only) | Humble / Jazzy | Apache-2.0 | https://github.com/ros2/rclcpp |

Each upstream package brings in its own transitive dependencies according to its build files. Read each upstream repository's `LICENSE` and `NOTICE` files for full transitive license terms.
