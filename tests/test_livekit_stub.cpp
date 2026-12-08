// Compile-and-run test exercising -DONESAY_WITH_LIVEKIT_CPP=1 against exact upstream
// github.com/livekit/client-sdk-cpp lowercase signatures:
// - livekit::initialize() / livekit::shutdown()
// - livekit::Room::connect(url, token, options) (strictly 3 args)
// - livekit::Room::disconnect()
// - lowerCamelCase livekit::RoomDelegate callbacks

#ifndef ONESAY_WITH_LIVEKIT_CPP
#error "test_livekit_stub.cpp must be compiled with -DONESAY_WITH_LIVEKIT_CPP=1"
#endif

#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>

#include <livekit/livekit.h>
#include <livekit/room.h>
#include <livekit/room_delegate.h>

#include "onesay/onesay.hpp"

namespace {

using namespace onesay::control;
using namespace onesay::control::generated;
using namespace onesay::rtc;

class StubJoinTransport final : public HttpTransport {
 public:
  HttpResponse send(const HttpRequest&) override {
    const std::string hdr = base64url_encode(reinterpret_cast<const std::uint8_t*>("{\"alg\":\"HS256\"}"), 15u);
    const std::string pay_json =
        R"({"attributes":{"onesay.consent.content_delivery":"denied","onesay.consent.epoch":"1"}})";
    const std::string pay = base64url_encode(
        reinterpret_cast<const std::uint8_t*>(pay_json.data()), pay_json.size());
    const std::string jwt = hdr + "." + pay + ".stub_sig";

    HttpResponse resp;
    resp.status_code = 200;
    resp.headers.emplace_back("Content-Type", "application/json");
    resp.body =
        R"({"data":{"agent_call_link_id":"acl_stub","connection_id":"conn_stub","room_id":"rm_stub","participant_id":"local_visitor","service_kind":"voice","connection_generation":1,"state":"active","expires_at":"2026-12-08T18:00:00Z","rejoin_secret":")" +
        std::string(43u, 'r') +
        R"(","content_consent_state":"denied","content_consent_epoch":1,"connection_material":{"type":"livekit","server_url":"wss://realtime.onesay.com","access_token":")" +
        jwt +
        R"(","expires_at":"2026-12-08T18:00:00Z"},"capabilities":{"audio":true,"data_packets":true,"data_tracks":false,"e2ee":false},"microphone_publication":{"publication_id":"pub_stub","binding_material":{"type":"livekit","bind_handle":"bh_stub","expires_at":"2026-12-08T18:00:00Z"}}}})";
    return resp;
  }
};

class OneSayLiveKitDelegate final : public livekit::RoomDelegate {
 public:
  explicit OneSayLiveKitDelegate(ConsentObserver& observer) : observer_(observer) {}

  void onConnectionStateChanged(livekit::Room& room, const livekit::ConnectionStateChangedEvent& event) override {
    if (event.state == livekit::ConnectionState::Connected) {
      ++connected_events_;
      observer_.on_connected(room.local_attributes());
    }
  }

  void onReconnecting(livekit::Room&, const livekit::ReconnectingEvent&) override {
    ++reconnecting_events_;
    observer_.on_reconnecting();
  }

  void onReconnected(livekit::Room& room, const livekit::ReconnectedEvent&) override {
    ++reconnected_events_;
    observer_.on_reconnected(room.local_attributes());
  }

  void onParticipantAttributesChanged(
      livekit::Room& room,
      const livekit::ParticipantAttributesChangedEvent& event) override {
    ++attr_events_;
    observer_.on_participant_attributes_changed(
        event.participant_identity,
        room.local_identity(),
        event.participant_attributes,
        event.changed_attributes);
  }

  void onDisconnected(livekit::Room&, const livekit::DisconnectedEvent&) override {
    ++disconnected_events_;
  }

  int connected_events() const noexcept { return connected_events_; }
  int reconnecting_events() const noexcept { return reconnecting_events_; }
  int reconnected_events() const noexcept { return reconnected_events_; }
  int attr_events() const noexcept { return attr_events_; }
  int disconnected_events() const noexcept { return disconnected_events_; }

 private:
  ConsentObserver& observer_;
  int connected_events_{0};
  int reconnecting_events_{0};
  int reconnected_events_{0};
  int attr_events_{0};
  int disconnected_events_{0};
};

void check(bool cond, const char* msg) {
  if (!cond) throw std::runtime_error(msg);
}

} // namespace

int main() {
  try {
    GuestTokenSourceConfig cfg;
    cfg.join_secret = std::string(43u, 'j');
    cfg.display_name = "Stub Visitor";
    cfg.transport = std::make_shared<StubJoinTransport>();

    auto token_source = TokenSource::create_guest(std::move(cfg));
    auto sm = std::make_shared<ConsentStateMachine>();
    ConsentObserver observer(sm, token_source);
    OneSayLiveKitDelegate delegate(observer);

    livekit::initialize(livekit::LogLevel::Info);
    {
      livekit::Room room;
      room.setDelegate(&delegate);

      livekit::RoomOptions opts;
      opts.auto_subscribe = true;
      const RoomConnectResult res = connect_livekit_room(room, token_source, opts);
      check(res.connected, "room.connect returned false");
      check(room.connect_calls() == 1, "expected 1 connect call");
      check(room.last_url() == "wss://realtime.onesay.com", "server_url mismatch");
      check(room.last_auto_subscribe(), "RoomOptions.auto_subscribe not forwarded");
      check(delegate.connected_events() == 1, "onConnectionStateChanged(Connected) not fired");

      room.simulate_reconnecting();
      check(delegate.reconnecting_events() == 1, "onReconnecting not fired");

      room.simulate_reconnected({
          {std::string(kConsentAttrContentDelivery), "granted"},
          {std::string(kConsentAttrEpoch), "2"},
      });
      check(delegate.reconnected_events() == 1, "onReconnected not fired");
      check(sm->effective_state() == VisitorContentConsentState::Granted, "expected Granted");
      check(sm->effective_epoch() == 2LL, "expected epoch 2");

      room.simulate_attributes_changed(
          "local_visitor",
          {{std::string(kConsentAttrEpoch), "2"}},
          {{std::string(kConsentAttrContentDelivery), "withdrawn"}});
      check(delegate.attr_events() == 1, "onParticipantAttributesChanged not fired");
      check(sm->effective_state() == VisitorContentConsentState::Withdrawn, "expected Withdrawn");

      check(room.disconnect(), "room.disconnect returned false");
      check(room.disconnect_calls() == 1, "expected 1 disconnect call");
      check(delegate.disconnected_events() == 1, "onDisconnected not fired");
    }
    token_source->clear_secrets();
    livekit::shutdown();
    check(livekit::stub_init_count() == 1 && livekit::stub_shutdown_count() == 1,
          "expected balanced livekit::initialize()/livekit::shutdown()");

    std::cout << "PASS livekit_cpp_upstream_lowercase_signature_stub_test\n";
    return 0;
  } catch (const std::exception& ex) {
    std::cerr << "FAIL livekit_cpp_upstream_lowercase_signature_stub_test: " << ex.what() << "\n";
    return 1;
  }
}
