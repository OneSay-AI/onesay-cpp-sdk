cmake_minimum_required(VERSION 3.16)

project(onesay_sdk
  VERSION 0.1.0
  DESCRIPTION "OneSay C++17 / ROS 2 SDK: OpenAPI-generated Control API and LiveKit-native pre-join RTC helpers"
  LANGUAGES CXX
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(ONESAY_IS_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(ONESAY_IS_TOP_LEVEL ON)
endif()

option(ONESAY_BUILD_TESTS "Build the OneSay C++17 unit and conformance test suite" ${ONESAY_IS_TOP_LEVEL})
option(ONESAY_BUILD_EXAMPLES "Build the OneSay C++17 quickstart and ROS 2 reference examples" ${ONESAY_IS_TOP_LEVEL})
option(ONESAY_ENABLE_CURL "Enable the optional libcurl HTTPS transport adapter" OFF)
option(ONESAY_WARNINGS_AS_ERRORS "Compile OneSay targets with strict warnings-as-errors" ${ONESAY_IS_TOP_LEVEL})

find_package(Threads REQUIRED)

function(onesay_apply_warnings target_name)
  if(MSVC)
    target_compile_options(${target_name} PRIVATE /W4 /permissive-)
    if(ONESAY_WARNINGS_AS_ERRORS)
      target_compile_options(${target_name} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target_name} PRIVATE -Wall -Wextra -pedantic)
    if(ONESAY_WARNINGS_AS_ERRORS)
      target_compile_options(${target_name} PRIVATE -Werror)
    endif()
  endif()
endfunction()

# Control API core library: onesay_control (zero mandatory external dependencies, ISO C++17)
add_library(onesay_control STATIC
  src/control/crypto.cpp
  src/control/json.cpp
  src/control/errors.cpp
  src/control/idempotency.cpp
  src/control/canonical.cpp
  src/control/transport.cpp
  src/control/pairing.cpp
  src/control/webhooks.cpp
  src/control/client.cpp
)
add_library(onesay::control ALIAS onesay_control)

target_compile_features(onesay_control PUBLIC cxx_std_17)
set_target_properties(onesay_control PROPERTIES
  EXPORT_NAME control
  CXX_STANDARD 17
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
)
target_include_directories(onesay_control
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(onesay_control PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(onesay_control PRIVATE ws2_32 bcrypt)
endif()
onesay_apply_warnings(onesay_control)

if(ONESAY_ENABLE_CURL)
  find_package(CURL REQUIRED)
  target_link_libraries(onesay_control PUBLIC CURL::libcurl)
  target_compile_definitions(onesay_control PUBLIC ONESAY_ENABLE_CURL=1)
endif()

# Realtime pre-join library: onesay_rtc (LiveKit-native composition, zero hidden livekit::Room)
add_library(onesay_rtc STATIC
  src/rtc/consent.cpp
  src/rtc/token_source.cpp
  src/rtc/e2ee.cpp
  src/rtc/diagnosis.cpp
)
add_library(onesay::rtc ALIAS onesay_rtc)

target_compile_features(onesay_rtc PUBLIC cxx_std_17)
set_target_properties(onesay_rtc PROPERTIES
  EXPORT_NAME rtc
  CXX_STANDARD 17
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS OFF
)
target_link_libraries(onesay_rtc PUBLIC onesay_control)
onesay_apply_warnings(onesay_rtc)

# Umbrella target: onesay_sdk (consumed via add_subdirectory or find_package(onesay_sdk))
add_library(onesay_sdk INTERFACE)
set_target_properties(onesay_sdk PROPERTIES EXPORT_NAME sdk)
add_library(onesay::sdk ALIAS onesay_sdk)
add_library(onesay_sdk::onesay_sdk ALIAS onesay_sdk)
target_link_libraries(onesay_sdk INTERFACE onesay_control onesay_rtc)

if(ONESAY_BUILD_EXAMPLES)
  add_executable(onesay_voice_agent_quickstart
    examples/voice_agent_quickstart.cpp
  )
  target_link_libraries(onesay_voice_agent_quickstart PRIVATE onesay::sdk)
  set_target_properties(onesay_voice_agent_quickstart PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
  )
  onesay_apply_warnings(onesay_voice_agent_quickstart)

  add_executable(onesay_ros2_voice_node_demo
    examples/ros2_voice_node/onesay_voice_node.cpp
  )
  target_link_libraries(onesay_ros2_voice_node_demo PRIVATE onesay::sdk)
  set_target_properties(onesay_ros2_voice_node_demo PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
  )
  onesay_apply_warnings(onesay_ros2_voice_node_demo)
endif()

if(ONESAY_BUILD_TESTS)
  enable_testing()
  add_executable(onesay_cpp_tests
    tests/test_main.cpp
    tests/test_second_tu.cpp
    tests/test_crypto_and_json.cpp
    tests/test_conformance.cpp
    tests/test_control_client.cpp
    tests/test_pairing_and_webhooks.cpp
    tests/test_rtc.cpp
  )
  target_link_libraries(onesay_cpp_tests PRIVATE onesay::sdk)
  if(WIN32)
    target_link_libraries(onesay_cpp_tests PRIVATE ws2_32)
  endif()
  set_target_properties(onesay_cpp_tests PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
  )
  onesay_apply_warnings(onesay_cpp_tests)
  add_test(NAME onesay_cpp_tests COMMAND onesay_cpp_tests)

  # Compile & run verification against exact upstream github.com/livekit/client-sdk-cpp
  # lowercase API signatures (-DONESAY_WITH_LIVEKIT_CPP=1).
  add_executable(onesay_livekit_stub_test
    tests/test_livekit_stub.cpp
  )
  target_compile_definitions(onesay_livekit_stub_test PRIVATE ONESAY_WITH_LIVEKIT_CPP=1)
  target_include_directories(onesay_livekit_stub_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/livekit_stub)
  target_link_libraries(onesay_livekit_stub_test PRIVATE onesay::sdk)
  set_target_properties(onesay_livekit_stub_test PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
  )
  onesay_apply_warnings(onesay_livekit_stub_test)
  add_test(NAME onesay_livekit_stub_test COMMAND onesay_livekit_stub_test)

  # Compile-check both reference examples' #ifdef ONESAY_WITH_LIVEKIT_CPP branches against
  # exact upstream lowercase signatures under strict warnings-as-errors.
  add_executable(onesay_quickstart_livekit_stub_check
    examples/voice_agent_quickstart.cpp
  )
  target_compile_definitions(onesay_quickstart_livekit_stub_check PRIVATE ONESAY_WITH_LIVEKIT_CPP=1)
  target_include_directories(onesay_quickstart_livekit_stub_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/livekit_stub)
  target_link_libraries(onesay_quickstart_livekit_stub_check PRIVATE onesay::sdk)
  set_target_properties(onesay_quickstart_livekit_stub_check PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
  )
  onesay_apply_warnings(onesay_quickstart_livekit_stub_check)

  add_executable(onesay_ros2_node_livekit_stub_check
    examples/ros2_voice_node/onesay_voice_node.cpp
  )
  target_compile_definitions(onesay_ros2_node_livekit_stub_check PRIVATE ONESAY_WITH_LIVEKIT_CPP=1)
  target_include_directories(onesay_ros2_node_livekit_stub_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/livekit_stub)
  target_link_libraries(onesay_ros2_node_livekit_stub_check PRIVATE onesay::sdk)
  set_target_properties(onesay_ros2_node_livekit_stub_check PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
  )
  onesay_apply_warnings(onesay_ros2_node_livekit_stub_check)
endif()

# Install & CMake package config export (for find_package(onesay_sdk) & ROS 2 colcon)
install(TARGETS onesay_control onesay_rtc onesay_sdk
  EXPORT onesay_sdkTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT onesay_sdkTargets
  FILE onesay_sdkTargets.cmake
  NAMESPACE onesay::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/onesay_sdk
)

configure_package_config_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/onesay_sdkConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/onesay_sdkConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/onesay_sdk
)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/onesay_sdkConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion
)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/onesay_sdkConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/onesay_sdkConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/onesay_sdk
)
