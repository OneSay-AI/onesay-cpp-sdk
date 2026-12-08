// OneSay ROS 2 Reference Voice Node (Humble / Iron / Jazzy + unmodified livekit/client-sdk-cpp).
//
// Architectural properties:
// - Caller-owned unmodified livekit::Room lives in main() and is NEVER hidden inside a OneSay wrapper.
// - Zero direct OS audio driver calls (LiveKit C++ SDK owns native audio capture and playback).
// - Zero client wall-clock JWT exp checks, zero post-join Control renewals, and zero outer connect timeouts.
// - Reconnecting callback performs zero teardown; ConsentObserver resynchronizes on Connected/Reconnected.

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

#include "onesay/onesay.hpp"

#ifdef ONESAY_WITH_ROS2
#include <rclcpp/rclcpp.hpp>
#include <std_msgs/msg/string.hpp>
#endif

#ifdef ONESAY_WITH_LIVEKIT_CPP
#include <livekit/livekit.h>
#include <livekit/room.h>
#endif

namespace {

#ifndef ONESAY_WITH_LIVEKIT_CPP
struct Ros2DemoRoomOptions {
  bool auto_subscribe{true};
};

struct Ros2DemoRoom {
  std::string url{};
  bool connected{false};

  bool connect(const std::string& server_url, const std::string& token, const Ros2DemoRoomOptions&) {
    url = server_url;
    connected = !server_url.empty() && !token.empty();
    return connected;
  }

  bool disconnect() {
    connected = false;
    return true;
  }
};

class Ros2DemoDeviceTransport final : public onesay::control::HttpTransport {
 public:
  onesay::control::HttpResponse send(const onesay::control::HttpRequest&) override {
    const std::string hdr = onesay::control::base64url_encode(
        reinterpret_cast<const std::uint8_t*>("{\"alg\":\"HS256\"}"), 15u);
    const std::string pay = onesay::control::base64url_encode(
        reinterpret_cast<const std::uint8_t*>("{\"sub\":\"robot_01\"}"), 18u);
    const std::string jwt = hdr + "." + pay + ".demo_sig";

    onesay::control::HttpResponse resp;
    resp.status_code = 200;
    resp.headers.emplace_back("Content-Type", "application/json");
    resp.body =
        "{\"data\":{"
        "\"room_id\":\"room_ros2_01\","
        "\"app_session_id\":\"appsess_ros2_01\","
        "\"connection\":{"
        "\"connection_id\":\"conn_ros2_01\","
        "\"room_id\":\"room_ros2_01\","
        "\"participant_id\":\"part_ros2_01\","
        "\"app_session_id\":\"appsess_ros2_01\","
        "\"service_kind\":\"device_agent_call\","
        "\"connection_generation\":1,"
        "\"state\":\"admitted\","
        "\"expires_at\":\"2026-12-08T18:00:00Z\","
        "\"connection_material\":{"
        "\"type\":\"livekit\","
        "\"server_url\":\"wss://realtime.onesay.com\","
        "\"access_token\":\"" + jwt + "\","
        "\"expires_at\":\"2026-12-08T18:00:00Z\"},"
        "\"capabilities\":{\"audio\":true,\"data_packets\":true,\"data_tracks\":false,\"e2ee\":false}},"
        "\"publication\":{\"publication_id\":\"pub_ros2_01\"}"
        "}}";
    return resp;
  }
};
#endif

#ifdef ONESAY_WITH_ROS2
class OneSayVoiceTelemetryNode : public rclcpp::Node {
 public:
  explicit OneSayVoiceTelemetryNode(std::shared_ptr<onesay::rtc::ConsentStateMachine> consent_sm)
      : rclcpp::Node("onesay_voice_node"), consent_sm_(std::move(consent_sm)) {
    consent_pub_ = this->create_publisher<std_msgs::msg::String>("onesay/consent_state", 10);
    unsub_ = consent_sm_->subscribe(true, [this](const onesay::rtc::ConsentSnapshot& snap) {
      std_msgs::msg::String msg;
      msg.data = std::string(onesay::control::generated::to_wire_value(snap.state))
          + ":" + std::to_string(snap.epoch);
      consent_pub_->publish(msg);
    });
  }

  ~OneSayVoiceTelemetryNode() override {
    if (unsub_) unsub_();
  }

 private:
  std::shared_ptr<onesay::rtc::ConsentStateMachine> consent_sm_;
  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr consent_pub_;
  onesay::rtc::ConsentStateMachine::Unsubscribe unsub_;
};
#endif

} // namespace

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  try {
    auto env = onesay::control::generated::OneSayEnvironment::production();
    if (const char* custom_url = std::getenv("ONESAY_BASE_URL"); custom_url != nullptr && custom_url[0] != '\0') {
      env = onesay::control::generated::OneSayEnvironment::custom(custom_url);
    }

    onesay::rtc::DeviceTokenSourceConfig dev_cfg;
    dev_cfg.environment = env;
    dev_cfg.device_id = "dev_robot_01";
    dev_cfg.agent_profile = std::string(onesay::rtc::kDefaultDeviceAgentProfile);
    dev_cfg.device_token_provider = []() -> std::string {
      if (const char* tok = std::getenv("ONESAY_DEVICE_TOKEN"); tok != nullptr && tok[0] != '\0') {
        return std::string(tok);
      }
      return "short_lived_device_bearer_token";
    };

#ifndef ONESAY_WITH_LIVEKIT_CPP
    dev_cfg.transport = std::make_shared<Ros2DemoDeviceTransport>();
#endif

    auto token_source = onesay::rtc::TokenSource::create_device(std::move(dev_cfg));
    auto consent_sm = std::make_shared<onesay::rtc::ConsentStateMachine>();
    onesay::rtc::ConsentObserver consent_observer(consent_sm);

#ifdef ONESAY_WITH_ROS2
    rclcpp::init(argc, argv);
    auto ros_node = std::make_shared<OneSayVoiceTelemetryNode>(consent_sm);
#endif

#ifdef ONESAY_WITH_LIVEKIT_CPP
    livekit::initialize();
    {
      livekit::Room room;
      livekit::RoomOptions room_options;
      room_options.auto_subscribe = true;

      const auto result = onesay::rtc::connect_livekit_room(room, token_source, room_options);
      std::cout << "[ros2_voice_node] Connected livekit::Room to " << result.server_url
                << " (room=" << result.room_name << ", ok=" << result.connected << ")\n";
#ifdef ONESAY_WITH_ROS2
      rclcpp::spin_some(ros_node);
#endif
      (void)room.disconnect();
    }
    livekit::shutdown();
#else
    Ros2DemoRoom room;
    Ros2DemoRoomOptions room_options;
    const auto result = onesay::rtc::connect_livekit_room(room, token_source, room_options);
    consent_observer.on_reconnecting(); // Explicit zero-teardown no-op.
    consent_observer.on_reconnected({
        {std::string(onesay::rtc::kConsentAttrContentDelivery), "granted"},
        {std::string(onesay::rtc::kConsentAttrEpoch), "2"},
    });
    std::cout << "[ros2_voice_node] Demo connected to " << result.server_url
              << " (room=" << result.room_name
              << ", consent=" << onesay::control::generated::to_wire_value(consent_sm->effective_state())
              << ", epoch=" << consent_sm->effective_epoch() << ")\n";
    (void)room.disconnect();
#endif

    token_source->clear_secrets();
#ifdef ONESAY_WITH_ROS2
    rclcpp::shutdown();
#endif
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "[ros2_voice_node] error: " << ex.what() << "\n";
    return 1;
  }
}
