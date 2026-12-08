#include "test_framework.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "onesay/control/client.hpp"
#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/json.hpp"
#include "onesay/control/transport.hpp"
#include "onesay/rtc/consent.hpp"
#include "onesay/rtc/diagnosis.hpp"
#include "onesay/rtc/e2ee.hpp"
#include "onesay/rtc/livekit_bridge.hpp"
#include "onesay/rtc/token_source.hpp"

namespace {

using namespace onesay::control;
using namespace onesay::control::generated;
using namespace onesay::rtc;

class ScriptedTransport final : public HttpTransport {
 public:
  using Handler = std::function<HttpResponse(const HttpRequest&)>;
  explicit ScriptedTransport(Handler h) : h_(std::move(h)) {}
  HttpResponse send(const HttpRequest& req) override {
    {
      std::lock_guard<std::mutex> lock(mu_);
      requests_.push_back(req);
    }
    return h_(req);
  }
  std::vector<HttpRequest> requests() const {
    std::lock_guard<std::mutex> lock(mu_);
    return requests_;
  }

 private:
  Handler h_;
  mutable std::mutex mu_;
  std::vector<HttpRequest> requests_;
};

std::string make_synthetic_jwt(const std::string& claims_json) {
  const std::string hdr = R"({"alg":"HS256","typ":"JWT"})";
  const std::string sig = "sig";
  return base64url_encode(reinterpret_cast<const std::uint8_t*>(hdr.data()), hdr.size()) + "." +
         base64url_encode(reinterpret_cast<const std::uint8_t*>(claims_json.data()), claims_json.size()) + "." +
         base64url_encode(reinterpret_cast<const std::uint8_t*>(sig.data()), sig.size());
}

struct FakeLiveKitRoomOptions {
  bool auto_subscribe{true};
};

struct FakeLiveKitRoom {
  std::string last_url{};
  std::string last_token{};
  bool auto_subscribe_seen{false};
  int connect_calls{0};

  bool connect(const std::string& url, const std::string& token, const FakeLiveKitRoomOptions& opts) {
    last_url = url;
    last_token = token;
    auto_subscribe_seen = opts.auto_subscribe;
    ++connect_calls;
    return true;
  }

  bool connect(const std::string& url, const std::string& token) {
    last_url = url;
    last_token = token;
    ++connect_calls;
    return true;
  }
};

class RecordingMediaKeySink final : public MediaKeySink {
 public:
  struct InstallEvent {
    std::string identity;
    int key_index;
    std::vector<std::uint8_t> copied_key;
    const std::uint8_t* caller_buf_ptr;
    std::size_t caller_buf_len;
  };
  struct ActivateEvent {
    std::string identity;
    int key_index;
  };

  void install_media_key(
      const std::vector<std::uint8_t>& key_data,
      const std::string& participant_identity,
      int key_index) override {
    std::lock_guard<std::mutex> lock(mu_);
    installs_.push_back(InstallEvent{
        participant_identity,
        key_index,
        key_data,
        key_data.data(),
        key_data.size(),
    });
  }

  void activate_sender_key_index(int key_index, const std::string& participant_identity) override {
    std::lock_guard<std::mutex> lock(mu_);
    activations_.push_back(ActivateEvent{participant_identity, key_index});
  }

  std::vector<InstallEvent> installs() const {
    std::lock_guard<std::mutex> lock(mu_);
    return installs_;
  }
  std::vector<ActivateEvent> activations() const {
    std::lock_guard<std::mutex> lock(mu_);
    return activations_;
  }

 private:
  mutable std::mutex mu_;
  std::vector<InstallEvent> installs_;
  std::vector<ActivateEvent> activations_;
};

} // namespace

ONESAY_TEST("rtc_guest_token_source_rotation_zero_exp_check_and_clear_secrets_race") {
  // JWT intentionally carries exp: 1 (1970) to verify server-authoritative expiry without local wall-clock checks.
  const std::string expired_jwt = make_synthetic_jwt(
      R"({"exp":1,"attributes":{"onesay.consent.content_delivery":"granted","onesay.consent.epoch":"1"}})");

  std::atomic<int> call_num{0};
  auto transport = std::make_shared<ScriptedTransport>([&](const HttpRequest& req) {
    ONESAY_CHECK(!req.find_header("Authorization").has_value());
    const int n = call_num.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (req.url.find("/visitor-consent/grant") != std::string::npos) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"visitor_content_consent_id":"vcc_1","room_id":"rm_g","purpose":"content_delivery","state":"granted","consent_epoch":2,"updated_at":"2026-12-08T12:00:00Z"}})",
      };
    }
    if (req.url.find("/visitor-consent/withdraw") != std::string::npos) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"visitor_content_consent_id":"vcc_1","room_id":"rm_g","purpose":"content_delivery","state":"withdrawn","consent_epoch":2,"updated_at":"2026-12-08T12:00:01Z"}})",
      };
    }
    const std::string rjs_1(43u, 'a');
    const std::string rjs_2(43u, 'b');
    const JsonValue body = parse_json(req.body);
    const JsonObject& body_obj = std::get<JsonObjectBox>(body.value).get();
    if (n == 1) {
      ONESAY_CHECK(body_obj.find("rejoin_secret") == body_obj.end());
    } else {
      ONESAY_CHECK_EQ(std::get<std::string>(body_obj.at("rejoin_secret").value), rjs_1);
    }
    const std::string& next_rjs = (n == 1) ? rjs_1 : rjs_2;
    return HttpResponse{
        200,
        {},
        R"({"data":{"agent_call_link_id":"acl_g","room_id":"rm_g","connection_id":"conn_g","participant_id":"p_g","service_kind":"voice","connection_generation":)" +
            std::to_string(n) + R"(,"state":"active","expires_at":"2026-12-08T13:00:00Z","rejoin_secret":")" +
            next_rjs +
            R"(","content_consent_state":"granted","content_consent_epoch":1,"connection_material":{"type":"livekit","server_url":"wss://realtime.onesay.com","access_token":")" +
            expired_jwt +
            R"(","expires_at":"2026-12-08T13:00:00Z"},"capabilities":{"audio":true,"data_packets":true,"data_tracks":false,"e2ee":false},"microphone_publication":{"publication_id":"pub_g","binding_material":{"type":"livekit","bind_handle":"bh_g","expires_at":"2026-12-08T13:00:00Z"}}}})",
    };
  });

  GuestTokenSourceConfig cfg;
  cfg.join_secret = std::string(43u, 'j');
  cfg.display_name = "Guest";
  cfg.transport = transport;
  auto ts = TokenSource::create_guest(cfg);

  // First fetch succeeds even though JWT exp == 1.
  const TokenResponse mat1 = ts->fetch();
  ONESAY_CHECK_EQ(mat1.server_url, std::string("wss://realtime.onesay.com"));
  ONESAY_CHECK_EQ(mat1.participant_token, expired_jwt);
  ONESAY_CHECK(ts->has_cached_rejoin_secret());

  // Second fetch sends rotated rejoin_secret.
  const TokenResponse mat2 = ts->fetch();
  ONESAY_CHECK_EQ(mat2.participant_token, expired_jwt);

  // Grant and withdraw visitor consent via TokenSource and ConsentObserver.
  auto sm = std::make_shared<ConsentStateMachine>();
  ConsentObserver observer(sm, ts);
  const auto granted = observer.grant_visitor_consent("2026-12-08");
  ONESAY_CHECK(granted.state == VisitorContentConsentState::Granted);
  ONESAY_CHECK_EQ(sm->effective_epoch(), 2LL);
  const auto withdrawn = observer.withdraw_visitor_consent();
  ONESAY_CHECK(withdrawn.state == VisitorContentConsentState::Withdrawn);
  ONESAY_CHECK(sm->effective_state() == VisitorContentConsentState::Withdrawn);

  // Concurrent clear_secrets() race: block in-flight transport, call clear_secrets(),
  // then let late transport return a rejoin_secret and verify late write-back is BLOCKED!
  std::mutex gate_mu;
  std::condition_variable gate_cv;
  bool in_flight_entered = false;
  bool allow_late_return = false;

  auto racing_transport = std::make_shared<ScriptedTransport>([&](const HttpRequest& req) {
    {
      std::lock_guard<std::mutex> lock(gate_mu);
      in_flight_entered = true;
    }
    gate_cv.notify_all();

    std::unique_lock<std::mutex> lock(gate_mu);
    gate_cv.wait(lock, [&]() { return allow_late_return; });
    ONESAY_CHECK(req.cancel_flag != nullptr);
    ONESAY_CHECK(req.cancel_flag->load(std::memory_order_acquire));

    const std::string late_rjs(43u, 'z');
    const std::string late_jwt = make_synthetic_jwt(R"({"sub":"late"})");
    return HttpResponse{
        200,
        {},
        R"({"data":{"agent_call_link_id":"acl_r","room_id":"rm_r","connection_id":"conn_r","participant_id":"p_r","service_kind":"voice","connection_generation":1,"state":"active","expires_at":"2026-12-08T13:00:00Z","rejoin_secret":")" +
            late_rjs +
            R"(","connection_material":{"type":"livekit","server_url":"wss://realtime.onesay.com","access_token":")" +
            late_jwt +
            R"(","expires_at":"2026-12-08T13:00:00Z"},"capabilities":{"audio":true,"data_packets":false,"data_tracks":false,"e2ee":false},"microphone_publication":{"publication_id":"pub_r","binding_material":{"type":"livekit","bind_handle":"bh_r","expires_at":"2026-12-08T13:00:00Z"}}}})",
    };
  });

  GuestTokenSourceConfig race_cfg;
  race_cfg.join_secret = std::string(43u, 'q');
  race_cfg.display_name = "RaceGuest";
  race_cfg.transport = racing_transport;
  auto race_ts = TokenSource::create_guest(race_cfg);

  std::atomic<bool> fetch_threw_cancelled{false};
  std::thread fetcher([&]() {
    try {
      (void)race_ts->fetch();
    } catch (const OneSayError& err) {
      if (err.type() == "sdk.request_cancelled") {
        fetch_threw_cancelled.store(true, std::memory_order_release);
      }
    }
  });

  {
    std::unique_lock<std::mutex> lock(gate_mu);
    gate_cv.wait(lock, [&]() { return in_flight_entered; });
  }
  race_ts->clear_secrets();
  {
    std::lock_guard<std::mutex> lock(gate_mu);
    allow_late_return = true;
  }
  gate_cv.notify_all();
  fetcher.join();

  ONESAY_CHECK(fetch_threw_cancelled.load(std::memory_order_acquire));
  ONESAY_CHECK(race_ts->is_cleared());
  ONESAY_CHECK(!race_ts->has_cached_rejoin_secret());
  ONESAY_CHECK(!race_ts->last_admission().has_value());
  ONESAY_CHECK_THROWS(race_ts->fetch(), OneSayError);

  // server_url containing #fragment or backslash MUST be rejected fail-closed.
  for (const std::string& bad_url :
       std::vector<std::string>{"wss://realtime.onesay.com#frag", "wss://realtime.onesay.com\\evil"}) {
    auto bad_url_transport = std::make_shared<ScriptedTransport>([&](const HttpRequest&) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"agent_call_link_id":"acl_b","room_id":"rm_b","connection_id":"conn_b","participant_id":"p_b","service_kind":"voice","connection_generation":1,"state":"active","expires_at":"2026-12-08T13:00:00Z","rejoin_secret":")" +
              std::string(43u, 'r') +
              R"(","connection_material":{"type":"livekit","server_url":")" + bad_url +
              R"(","access_token":")" + expired_jwt +
              R"(","expires_at":"2026-12-08T13:00:00Z"},"capabilities":{"audio":true,"data_packets":false,"data_tracks":false,"e2ee":false},"microphone_publication":{"publication_id":"pub_b","binding_material":{"type":"livekit","bind_handle":"bh_b","expires_at":"2026-12-08T13:00:00Z"}}}})",
      };
    });
    GuestTokenSourceConfig bad_cfg;
    bad_cfg.join_secret = std::string(43u, 'j');
    bad_cfg.display_name = "BadUrlGuest";
    bad_cfg.transport = bad_url_transport;
    auto bad_ts = TokenSource::create_guest(bad_cfg);
    ONESAY_CHECK_THROWS(bad_ts->fetch(), OneSayError);
  }
}

ONESAY_TEST("rtc_authenticated_202_polling_255_byte_precheck_and_delegated_guard") {
  const std::string auth_jwt = make_synthetic_jwt(R"({"sub":"p_auth"})");
  int attempt = 0;
  std::vector<int> sleep_delays;
  auto transport = std::make_shared<ScriptedTransport>([&attempt, &auth_jwt](const HttpRequest&) {
    ++attempt;
    if (attempt <= 2) {
      return HttpResponse{
          202,
          {},
          R"({"data":{"room_id":"rm_auth","state":"preparing","retry_after_ms":250}})",
      };
    }
    return HttpResponse{
        201,
        {},
        R"({"data":{"connection_id":"conn_auth","room_id":"rm_auth","participant_id":"p_auth","app_session_id":"as_1","service_kind":"voice","connection_generation":1,"state":"active","expires_at":"2026-12-08T13:00:00Z","connection_material":{"type":"livekit","server_url":"wss://realtime.onesay.com","access_token":")" +
            auth_jwt +
            R"(","expires_at":"2026-12-08T13:00:00Z"},"capabilities":{"audio":true,"data_packets":true,"data_tracks":false,"e2ee":false}}})",
    };
  });

  ControlClientConfig cc_cfg;
  cc_cfg.bearer_token = "user_bearer_token";
  cc_cfg.transport = transport;
  auto cc = std::make_shared<ControlClient>(cc_cfg);

  AuthenticatedTokenSourceConfig auth_cfg;
  auth_cfg.control_client = cc;
  auth_cfg.room_id = "rm_auth";
  auth_cfg.app_session_id = "as_1";
  auth_cfg.idempotency_key = "base_key_001";

  TokenSourceOptions opts;
  opts.sleep_fn = [&sleep_delays](int ms, const std::shared_ptr<std::atomic<bool>>&) {
    sleep_delays.push_back(ms);
    return true;
  };

  auto ts = TokenSource::create_authenticated(auth_cfg, opts);
  FakeLiveKitRoom room;
  FakeLiveKitRoomOptions lk_opts;
  const RoomConnectResult res = connect_livekit_room(room, ts, lk_opts);
  ONESAY_CHECK(res.connected);
  ONESAY_CHECK_EQ(room.connect_calls, 1);
  ONESAY_CHECK_EQ(room.last_url, std::string("wss://realtime.onesay.com"));
  ONESAY_CHECK_EQ(room.last_token, auth_jwt);
  ONESAY_CHECK_EQ(sleep_delays.size(), static_cast<std::size_t>(2u));
  ONESAY_CHECK_EQ(sleep_delays[0], 250);

  const auto reqs = transport->requests();
  ONESAY_CHECK_EQ(reqs.size(), static_cast<std::size_t>(3u));
  ONESAY_CHECK_EQ(std::string(*reqs[0].find_header("Idempotency-Key")), std::string("base_key_001"));
  ONESAY_CHECK_EQ(std::string(*reqs[1].find_header("Idempotency-Key")), std::string("base_key_001:ready-1"));
  ONESAY_CHECK_EQ(std::string(*reqs[2].find_header("Idempotency-Key")), std::string("base_key_001:ready-2"));

  // 255-byte ceiling pre-check before sleep: 250-char base key + ":ready-1" (8 chars) = 258 > 255 => 0 sleeps!
  {
    int precheck_sleeps = 0;
    auto always_202 = std::make_shared<ScriptedTransport>([](const HttpRequest&) {
      return HttpResponse{202, {}, R"({"data":{"room_id":"rm_auth","state":"preparing","retry_after_ms":1000}})"};
    });
    ControlClientConfig c2;
    c2.bearer_token = "user_bearer_token";
    c2.transport = always_202;
    AuthenticatedTokenSourceConfig a2;
    a2.control_client = std::make_shared<ControlClient>(c2);
    a2.room_id = "rm_auth";
    a2.app_session_id = "as_1";
    a2.idempotency_key = std::string(250u, 'k');
    TokenSourceOptions o2;
    o2.sleep_fn = [&precheck_sleeps](int, const std::shared_ptr<std::atomic<bool>>&) {
      ++precheck_sleeps;
      return true;
    };
    auto ts2 = TokenSource::create_authenticated(a2, o2);
    ONESAY_CHECK_THROWS(ts2->fetch(), OneSayError);
    ONESAY_CHECK_EQ(precheck_sleeps, 0);
  }

  // Delegated guard part 1: delegation_id without explicit idempotency_key fails closed on fetch().
  {
    AuthenticatedTokenSourceConfig no_key_del;
    no_key_del.control_client = cc;
    no_key_del.room_id = "rm_auth";
    no_key_del.app_session_id = "as_1";
    no_key_del.delegation_id = "dlg_123";
    auto ts_missing = TokenSource::create_authenticated(no_key_del);
    ONESAY_CHECK_THROWS(ts_missing->fetch(), OneSayError);
  }

  // Delegated guard part 2: delegation_id WITH explicit idempotency_key and HTTP 202 preparing
  // MUST NOT silently auto-retry with :ready-1 (requires a fresh Consent-bound retry; 0 sleeps).
  {
    int del_sleeps = 0;
    auto always_202 = std::make_shared<ScriptedTransport>([](const HttpRequest&) {
      return HttpResponse{202, {}, R"({"data":{"room_id":"rm_auth","state":"preparing","retry_after_ms":500}})"};
    });
    ControlClientConfig c3;
    c3.bearer_token = "user_bearer_token";
    c3.transport = always_202;
    AuthenticatedTokenSourceConfig del_cfg;
    del_cfg.control_client = std::make_shared<ControlClient>(c3);
    del_cfg.room_id = "rm_auth";
    del_cfg.app_session_id = "as_1";
    del_cfg.delegation_id = "dlg_123";
    del_cfg.idempotency_key = "del_key_00001";
    TokenSourceOptions o3;
    o3.sleep_fn = [&del_sleeps](int, const std::shared_ptr<std::atomic<bool>>&) {
      ++del_sleeps;
      return true;
    };
    auto ts_del = TokenSource::create_authenticated(del_cfg, o3);
    bool caught_del_202 = false;
    try {
      (void)ts_del->fetch();
    } catch (const OneSayError& err) {
      caught_del_202 = (err.status() == 202 && err.type() == "sdk.rtc_room_preparing" && err.retryable());
    }
    ONESAY_CHECK(caught_del_202);
    ONESAY_CHECK_EQ(del_sleeps, 0);
    ONESAY_CHECK_EQ(always_202->requests().size(), static_cast<std::size_t>(1u));
  }
}

ONESAY_TEST("rtc_device_token_source_zero_registry_digest_and_202_retry") {
  const std::string dev_jwt = make_synthetic_jwt(R"({"sub":"p_dev"})");
  int attempt = 0;
  auto transport = std::make_shared<ScriptedTransport>([&attempt, &dev_jwt](const HttpRequest& req) {
    ONESAY_CHECK(!req.find_header("OneSay-Registry-Digest").has_value());
    ONESAY_CHECK(req.find_header("Authorization").has_value());
    ++attempt;
    if (attempt == 1) {
      return HttpResponse{202, {}, R"({"data":{"room_id":"rm_dev","state":"preparing","retry_after_ms":100}})"};
    }
    return HttpResponse{
        201,
        {},
        R"({"data":{"room_id":"rm_dev","app_session_id":"as_dev","connection":{"connection_id":"conn_dev","room_id":"rm_dev","participant_id":"p_dev","app_session_id":"as_dev","service_kind":"voice","connection_generation":1,"state":"active","expires_at":"2026-12-08T13:00:00Z","connection_material":{"type":"livekit","server_url":"wss://realtime.onesay.com","access_token":")" +
            dev_jwt +
            R"(","expires_at":"2026-12-08T13:00:00Z"},"capabilities":{"audio":true,"data_packets":true,"data_tracks":false,"e2ee":false}},"publication":{"publication_id":"pub_dev","signal_id":"sig_1","room_id":"rm_dev","participant_id":"p_dev","source_id":"src_1","connection_id":"conn_dev","connection_generation":1,"publication_generation":1,"profile":"audio","media_direction":"publish","desired_state":"active","state":"active","authority_expires_at":"2026-12-08T13:00:00Z","binding_material":{"type":"livekit","bind_handle":"bh_dev","expires_at":"2026-12-08T13:00:00Z"}}}})",
    };
  });

  DeviceTokenSourceConfig cfg;
  cfg.device_id = "dev_1";
  cfg.device_token_provider = []() { return std::string("short_lived_device_tok"); };
  cfg.idempotency_key = "dev_idem_001";
  cfg.transport = transport;
  TokenSourceOptions opts;
  opts.sleep_fn = [](int, const std::shared_ptr<std::atomic<bool>>&) { return true; };

  auto ts = TokenSource::create_device(cfg, opts);
  const TokenResponse mat = ts->fetch();
  ONESAY_CHECK_EQ(mat.participant_token, dev_jwt);
  ONESAY_CHECK_EQ(transport->requests().size(), static_cast<std::size_t>(2u));
  ONESAY_CHECK_EQ(std::string(*transport->requests()[1].find_header("Idempotency-Key")),
                  std::string("dev_idem_001:ready-1"));
}

ONESAY_TEST("rtc_consent_state_machine_and_observer_monotonic_and_empty_identity") {
  auto sm = std::make_shared<ConsentStateMachine>();
  std::vector<ConsentSnapshot> observed;
  auto unsub = sm->subscribe(false, [&observed](const ConsentSnapshot& snap) {
    observed.push_back(snap);
  });

  ConsentObserver obs(sm);
  ONESAY_CHECK(obs.on_connected({
      {std::string(kConsentAttrContentDelivery), "denied"},
      {std::string(kConsentAttrEpoch), "1"},
  }));
  ONESAY_CHECK(sm->effective_state() == VisitorContentConsentState::Denied);
  ONESAY_CHECK_EQ(sm->effective_epoch(), 1LL);

  // on_reconnecting is strictly zero-side-effect.
  obs.on_reconnecting();
  ONESAY_CHECK_EQ(observed.size(), static_cast<std::size_t>(1u));

  // Empty identity MUST be rejected (prevents "" == "" false match).
  ONESAY_CHECK(!obs.on_participant_attributes_changed(
      "", "", {{std::string(kConsentAttrContentDelivery), "granted"}, {std::string(kConsentAttrEpoch), "2"}}, {}));
  ONESAY_CHECK_EQ(sm->effective_epoch(), 1LL);

  // Remote participant MUST be ignored.
  ONESAY_CHECK(!obs.on_participant_attributes_changed(
      "remote_p", "local_p",
      {{std::string(kConsentAttrContentDelivery), "granted"}, {std::string(kConsentAttrEpoch), "2"}}, {}));
  ONESAY_CHECK_EQ(sm->effective_epoch(), 1LL);

  // Partial diff merge for local participant advances epoch.
  ONESAY_CHECK(obs.on_participant_attributes_changed(
      "local_p", "local_p",
      {{std::string(kConsentAttrEpoch), "2"}},
      {{std::string(kConsentAttrContentDelivery), "granted"}}));
  ONESAY_CHECK(sm->effective_state() == VisitorContentConsentState::Granted);
  ONESAY_CHECK_EQ(sm->effective_epoch(), 2LL);

  // Same-epoch Granted -> Withdrawn allowed, regression Denied/lower epoch rejected.
  ONESAY_CHECK(obs.on_reconnected({
      {std::string(kConsentAttrContentDelivery), "withdrawn"},
      {std::string(kConsentAttrEpoch), "2"},
  }));
  ONESAY_CHECK(sm->effective_state() == VisitorContentConsentState::Withdrawn);

  ONESAY_CHECK(!sm->apply(ConsentSnapshot{VisitorContentConsentState::Granted, 2}));
  ONESAY_CHECK(!sm->apply(ConsentSnapshot{VisitorContentConsentState::Granted, 1}));
  ONESAY_CHECK(sm->effective_state() == VisitorContentConsentState::Withdrawn);

  unsub();
  ONESAY_CHECK(sm->apply(ConsentSnapshot{VisitorContentConsentState::Granted, 3}));
  ONESAY_CHECK_EQ(observed.size(), static_cast<std::size_t>(3u)); // unsubscribed before epoch 3

  // Unsubscribe closure outliving ConsentStateMachine MUST be safe (zero UAF).
  ConsentStateMachine::Unsubscribe dangling_safe_unsub;
  {
    ConsentStateMachine ephemeral;
    dangling_safe_unsub = ephemeral.subscribe(false, [](const ConsentSnapshot&) {});
  }
  dangling_safe_unsub();
  dangling_safe_unsub();
}

ONESAY_TEST("rtc_e2ee_key_poller_future_before_active_hkdf_and_transient_retention") {
  // Variable fractional-second RFC 3339 parsing.
  const auto t_base = parse_iso8601_unix_ms("2026-12-08T12:00:00Z");
  const auto t_frac1 = parse_iso8601_unix_ms("2026-12-08T12:00:00.5Z");
  const auto t_frac6 = parse_iso8601_unix_ms("2026-12-08T12:00:00.500000+00:00");
  ONESAY_CHECK(t_base.has_value() && t_frac1.has_value() && t_frac6.has_value());
  ONESAY_CHECK_EQ(*t_frac1 - *t_base, 500LL);
  ONESAY_CHECK_EQ(*t_frac6, *t_frac1);

  const std::vector<std::uint8_t> k_recv(32u, 0x11u);
  const std::vector<std::uint8_t> k_active(32u, 0x22u);
  const std::vector<std::uint8_t> k_future(32u, 0x33u);

  auto sink = std::make_shared<RecordingMediaKeySink>();
  std::atomic<int> poll_call{0};
  std::vector<E2eeKeyPollErrorEvent> errors;

  E2eeKeyPollerConfig cfg;
  cfg.connection_id = "conn_e2ee";
  cfg.connection_generation = 1;
  cfg.sink = sink;
  cfg.derive_hkdf = true;
  cfg.hkdf_info_prefix = "onesay-e2ee-test";
  cfg.now_unix_ms = [t_base]() { return *t_base + 5000LL; };
  cfg.on_error = [&errors](const E2eeKeyPollErrorEvent& ev) { errors.push_back(ev); };
  cfg.fetch_keys = [&]() -> RTCMediaKeysResource {
    const int c = poll_call.fetch_add(1, std::memory_order_acq_rel) + 1;
    if (c == 2) {
      throw decode_api_error("rate limited", 429, "req_429", 1000);
    }
    RTCMediaKeysResource res;
    res.connection_id = "conn_e2ee";
    res.connection_generation = 1;
    res.media_encryption = "e2ee";
    res.root_version = "v1";
    res.issued_at = "2026-12-08T12:00:00Z";
    res.expires_at = "2026-12-08T13:00:00Z";

    RTCMediaKeySender sender;
    sender.publisher_identity = "local_agent";

    RTCMediaKeyEntry active_e;
    active_e.epoch = 10;
    active_e.key_index = 10 % kE2eeKeyringSize;
    active_e.key = base64_encode(k_active);
    active_e.starts_at = "2026-12-08T12:00:00Z";
    active_e.ends_at = "2026-12-08T12:01:00Z";

    RTCMediaKeyEntry future_e;
    future_e.epoch = 11;
    future_e.key_index = 11 % kE2eeKeyringSize;
    future_e.key = base64_encode(k_future);
    future_e.starts_at = "2026-12-08T12:01:00Z";
    future_e.ends_at = "2026-12-08T12:02:00Z";

    sender.keys = {active_e, future_e};
    res.sender = sender;

    RTCMediaKeyReceiver recv;
    recv.publication_id = "pub_remote";
    recv.publisher_identity = "remote_peer";
    RTCMediaKeyEntry recv_e;
    recv_e.epoch = 1;
    recv_e.key_index = 1;
    recv_e.key = base64_encode(k_recv);
    recv_e.starts_at = "2026-12-08T12:00:00Z";
    recv_e.ends_at = "2026-12-08T12:01:00Z";
    recv.keys = {recv_e};
    res.receivers = {recv};
    return res;
  };

  E2eeKeyPoller poller(cfg);
  ONESAY_CHECK(poller.refresh_once());

  const auto installs = sink->installs();
  ONESAY_CHECK_EQ(installs.size(), static_cast<std::size_t>(3u));
  // Order MUST be: receiver first, then future sender epoch (11), then active sender epoch (10)!
  ONESAY_CHECK_EQ(installs[0].identity, std::string("remote_peer"));
  ONESAY_CHECK_EQ(installs[1].identity, std::string("local_agent"));
  ONESAY_CHECK_EQ(installs[1].key_index, 11);
  ONESAY_CHECK_EQ(installs[2].identity, std::string("local_agent"));
  ONESAY_CHECK_EQ(installs[2].key_index, 10);

  // Verify HKDF-SHA256 derivation differs from raw 0x22.. key and has exact 32-byte length.
  ONESAY_CHECK_EQ(installs[2].copied_key.size(), static_cast<std::size_t>(32u));
  ONESAY_CHECK(installs[2].copied_key != k_active);

  const auto acts = sink->activations();
  ONESAY_CHECK_EQ(acts.size(), static_cast<std::size_t>(1u));
  ONESAY_CHECK_EQ(acts[0].key_index, 10);

  // Second poll hits HTTP 429: MUST retain existing installed keys without dropping state.
  ONESAY_CHECK(!poller.refresh_once());
  ONESAY_CHECK_EQ(errors.size(), static_cast<std::size_t>(1u));
  ONESAY_CHECK(errors[0].retained_existing_keys);
  ONESAY_CHECK_EQ(errors[0].error.status(), 429);
  const auto st = poller.stats();
  ONESAY_CHECK_EQ(st.installed_key_count, static_cast<std::size_t>(3u));
  ONESAY_CHECK_EQ(st.consecutive_failures, 1);
  ONESAY_CHECK(st.active_sender_epoch.has_value());
  ONESAY_CHECK_EQ(*st.active_sender_epoch, 10LL);
  poller.stop();
}

ONESAY_TEST("rtc_diagnosis_unmatched_room_id_returns_empty_and_matched_returns_reason") {
  auto transport = std::make_shared<ScriptedTransport>([](const HttpRequest& req) {
    if (req.url.find("/v1/rtc/connections/") != std::string::npos) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"connection_id":"conn_diag","room_id":"rm_diag","participant_id":"p_diag","app_session_id":"as_1","service_kind":"voice","connection_generation":1,"state":"revoked","expires_at":"2026-12-08T13:00:00Z","revoked_at":"2026-12-08T12:00:00Z"}})",
      };
    }
    return HttpResponse{
        200,
        {},
        R"({"data":[{"id":"call_old","room_id":"rm_old_history","state":"ended","end_reason":"completed"}]})",
    };
  });

  ControlClientConfig cfg;
  cfg.bearer_token = "diag_client_token";
  cfg.transport = transport;
  ControlClient client(cfg);

  // Connection diagnosis returns authoritative revoked state and timestamp.
  const auto d1 = fetch_call_end_reason(client, CallEndDiagnosisRequest{"conn_diag", "", ""});
  ONESAY_CHECK(!d1.empty());
  ONESAY_CHECK_EQ(d1.state, std::string("revoked"));
  ONESAY_CHECK_EQ(d1.revoked_at, std::string("2026-12-08T12:00:00Z"));

  // Device lookup with explicit room_id that does NOT match historical call MUST return empty diagnosis.
  const auto d_miss = fetch_call_end_reason(client, CallEndDiagnosisRequest{"", "dev_1", "rm_current_missing"});
  ONESAY_CHECK(d_miss.empty());

  // Device lookup with matching room_id returns that call.
  const auto d_hit = fetch_call_end_reason(client, CallEndDiagnosisRequest{"", "dev_1", "rm_old_history"});
  ONESAY_CHECK(!d_hit.empty());
  ONESAY_CHECK_EQ(d_hit.room_id, std::string("rm_old_history"));
  ONESAY_CHECK_EQ(d_hit.end_reason, std::string("completed"));
}
