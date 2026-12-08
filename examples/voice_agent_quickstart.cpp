// OneSay C++17 Quickstart: LiveKit-native composition with unmodified upstream livekit/client-sdk-cpp.
//
// Build with upstream livekit/client-sdk-cpp and libcurl:
//   -DONESAY_ENABLE_CURL=ON -DONESAY_WITH_LIVEKIT_CPP=1
//
// Without ONESAY_WITH_LIVEKIT_CPP, this executable runs a zero-network demonstration
// showing the exact pre-join TokenSource + connect_livekit_room + ConsentObserver flow.

#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <string>

#include "onesay/onesay.hpp"

#ifdef ONESAY_WITH_LIVEKIT_CPP
#include <livekit/livekit.h>
#include <livekit/room.h>
#endif

namespace {

#ifndef ONESAY_WITH_LIVEKIT_CPP
struct DemoRoomOptions {
  bool auto_subscribe{true};
};

// Minimal offline stand-in matching unmodified upstream livekit::Room::connect(url, token, options).
struct DemoLiveKitRoom {
  std::string connected_url{};
  bool connected{false};

  bool connect(const std::string& url, const std::string& token, const DemoRoomOptions&) {
    connected_url = url;
    connected = !url.empty() && !token.empty();
    return connected;
  }

  bool disconnect() {
    connected = false;
    return true;
  }
};

class DemoJoinTransport final : public onesay::control::HttpTransport {
 public:
  onesay::control::HttpResponse send(const onesay::control::HttpRequest&) override {
    // Construct a minimal 3-segment JWT carrying initial consent attributes (zero secrets).
    const std::string hdr = onesay::control::base64url_encode(
        reinterpret_cast<const std::uint8_t*>("{\"alg\":\"HS256\"}"), 15u);
    const std::string pay_json =
        "{\"attributes\":{\"onesay.consent.content_delivery\":\"granted\",\"onesay.consent.epoch\":\"1\"}}";
    const std::string pay = onesay::control::base64url_encode(
        reinterpret_cast<const std::uint8_t*>(pay_json.data()), pay_json.size());
    const std::string jwt = hdr + "." + pay + ".demo_sig";

    onesay::control::HttpResponse resp;
    resp.status_code = 200;
    resp.headers.emplace_back("Content-Type", "application/json");
    resp.body =
        "{\"data\":{"
        "\"agent_call_link_id\":\"acl_demo_01\","
        "\"connection_id\":\"conn_demo_01\","
        "\"room_id\":\"room_demo_01\","
        "\"participant_id\":\"part_demo_01\","
        "\"service_kind\":\"agent_call\","
        "\"connection_generation\":1,"
        "\"state\":\"admitted\","
        "\"expires_at\":\"2026-12-08T18:00:00Z\","
        "\"connection_material\":{"
        "\"type\":\"livekit\","
        "\"server_url\":\"wss://realtime.onesay.com\","
        "\"access_token\":\"" + jwt + "\","
        "\"expires_at\":\"2026-12-08T18:00:00Z\"},"
        "\"capabilities\":{\"audio\":true,\"data_packets\":true,\"data_tracks\":false,\"e2ee\":false},"
        "\"microphone_publication\":{\"publication_id\":\"pub_demo_01\"},"
        "\"rejoin_secret\":\"" + std::string(43u, 'r') + "\","
        "\"content_consent_state\":\"granted\","
        "\"content_consent_epoch\":1"
        "}}";
    return resp;
  }
};
#endif

} // namespace

int main() {
  try {
    // 1. Environment defaults to Production (https://api.onesay.com); override via ONESAY_BASE_URL for regional nodes.
    auto env = onesay::control::generated::OneSayEnvironment::production();
    if (const char* custom_url = std::getenv("ONESAY_BASE_URL"); custom_url != nullptr && custom_url[0] != '\0') {
      env = onesay::control::generated::OneSayEnvironment::custom(custom_url);
    }

    // 2. Parse an RFC 8628 hardware companion QR URL (strict HTTPS + Crockford Base32 normalization).
    const auto qr = onesay::control::parse_pairing_qr_url(
        "https://api.onesay.com/pair?code=ab23-45");
    std::cout << "Parsed hardware pairing code: " << qr.formatted_user_code
              << " (host=" << qr.host << ")\n";

    // 3. Configure Mode A Guest TokenSource and non-intrusive ConsentObserver.
    onesay::rtc::GuestTokenSourceConfig cfg;
    cfg.environment = env;
    cfg.display_name = "C++ Visitor";
    if (const char* env_secret = std::getenv("ONESAY_JOIN_SECRET"); env_secret != nullptr && env_secret[0] != '\0') {
      cfg.join_secret = env_secret;
    } else {
      cfg.join_secret = std::string(43u, 'j');
    }

#ifdef ONESAY_WITH_LIVEKIT_CPP
    auto token_source = onesay::rtc::TokenSource::create_guest(std::move(cfg));
    auto consent_sm = std::make_shared<onesay::rtc::ConsentStateMachine>();
    onesay::rtc::ConsentObserver consent_observer(consent_sm, token_source);

    // Caller creates and owns unmodified upstream livekit::Room directly inside
    // livekit::initialize() / livekit::shutdown() lifetime boundaries.
    livekit::initialize();
    {
      livekit::Room room;
      livekit::RoomOptions room_options;
      room_options.auto_subscribe = true;

      const auto result = onesay::rtc::connect_livekit_room(room, token_source, room_options);
      std::cout << "Connected unmodified livekit::Room to " << result.server_url
                << " (room=" << result.room_name << ", connected=" << result.connected << ")\n";
      if (result.admission.has_value() && result.admission->consent.has_value()) {
        consent_sm->apply(*result.admission->consent);
      }

      // Disconnect and clear in-memory seat secrets on hangup before livekit::shutdown().
      (void)room.disconnect();
    }
    token_source->clear_secrets();
    livekit::shutdown();
#else
    cfg.transport = std::make_shared<DemoJoinTransport>();
    auto token_source = onesay::rtc::TokenSource::create_guest(std::move(cfg));
    auto consent_sm = std::make_shared<onesay::rtc::ConsentStateMachine>();
    onesay::rtc::ConsentObserver consent_observer(consent_sm, token_source);

    DemoLiveKitRoom room;
    DemoRoomOptions room_options;
    const auto result = onesay::rtc::connect_livekit_room(room, token_source, room_options);
    if (result.admission.has_value() && result.admission->consent.has_value()) {
      consent_sm->apply(*result.admission->consent);
    }
    consent_observer.on_connected({
        {std::string(onesay::rtc::kConsentAttrContentDelivery), "granted"},
        {std::string(onesay::rtc::kConsentAttrEpoch), "1"},
    });

    std::cout << "Quickstart demo connected to " << result.server_url
              << " (room=" << result.room_name
              << ", consent=" << onesay::control::generated::to_wire_value(consent_sm->effective_state())
              << ", epoch=" << consent_sm->effective_epoch() << ")\n";

    (void)room.disconnect();
    token_source->clear_secrets();
#endif
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "OneSay quickstart error: " << ex.what() << "\n";
    return 1;
  }
}
