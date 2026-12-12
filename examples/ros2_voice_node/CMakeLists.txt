cmake_minimum_required(VERSION 3.16)
project(onesay_ros2_voice_node VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(std_msgs REQUIRED)
find_package(onesay_sdk REQUIRED)
find_package(LiveKit QUIET)

add_executable(onesay_voice_node onesay_voice_node.cpp)
target_compile_definitions(onesay_voice_node PRIVATE ONESAY_WITH_ROS2=1)
target_link_libraries(onesay_voice_node PRIVATE onesay::sdk)
ament_target_dependencies(onesay_voice_node rclcpp std_msgs)

if(LiveKit_FOUND)
  target_compile_definitions(onesay_voice_node PRIVATE ONESAY_WITH_LIVEKIT_CPP=1)
  target_link_libraries(onesay_voice_node PRIVATE LiveKit::livekit)
endif()

install(TARGETS onesay_voice_node
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
