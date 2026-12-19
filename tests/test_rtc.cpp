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

// Records every sink call in order: key installs and sender key-index activations.
class OrderedMediaKeySink final : public MediaKeySink {
 public:
  struct Event {
    bool activation{false};
    std::string identity{};
    int key_index{0};
    std::vector<std::uint8_t> key{};
  };

  void install_media_key(
      const std::vector<std::uint8_t>& key_data,
      const std::string& participant_identity,
      int key_index) override {
    std::lock_guard<std::mutex> lock(mu_);
    events_.push_back(Event{false, participant_identity, key_index, key_data});
  }

  void activate_sender_key_index(int key_index, const std::string& participant_identity) override {
    std::lock_guard<std::mutex> lock(mu_);
    events_.push_back(Event{true, participant_identity, key_index, {}});
  }

  std::vector<Event> take() {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<Event> out = std::move(events_);
    events_.clear();
    return out;
  }

  std::size_t size() const {
    std::lock_guard<std::mutex> lock(mu_);
    return events_.size();
  }

 private:
  mutable std::mutex mu_;
  std::vector<Event> events_;
};

// Injectable one-shot deferral: tasks run only when the test pumps them, on the test thread.
class ManualDefer {
 public:
  MediaKeyDeferFn hook() {
    return [this](std::chrono::milliseconds wait, std::function<void()> task) {
      auto cancelled = std::make_shared<std::atomic<bool>>(false);
      {
        std::lock_guard<std::mutex> lock(mu_);
        tasks_.push_back(Task{wait, std::move(task), cancelled});
      }
      return std::function<void()>([cancelled]() { cancelled->store(true); });
    };
  }

  std::size_t pending() const {
    std::lock_guard<std::mutex> lock(mu_);
    std::size_t live = 0u;
    for (const auto& task : tasks_) {
      if (!task.cancelled->load()) ++live;
    }
    return live;
  }

  // Runs the oldest live task and returns its delay in milliseconds, or -1 when none is left.
  long long run_next() {
    Task task;
    {
      std::lock_guard<std::mutex> lock(mu_);
      while (!tasks_.empty() && tasks_.front().cancelled->load()) {
        tasks_.erase(tasks_.begin());
      }
      if (tasks_.empty()) return -1;
      task = std::move(tasks_.front());
      tasks_.erase(tasks_.begin());
    }
    task.fn();
    return static_cast<long long>(task.wait.count());
  }

  std::vector<long long> run_all() {
    std::vector<long long> waits;
    for (int guard = 0; guard < 100; ++guard) {
      const long long wait = run_next();
      if (wait < 0) return waits;
      waits.push_back(wait);
    }
    throw std::runtime_error("deferred tasks never settle");
  }

 private:
  struct Task {
    std::chrono::milliseconds wait{0};
    std::function<void()> fn{};
    std::shared_ptr<std::atomic<bool>> cancelled{};
  };

  mutable std::mutex mu_;
  std::vector<Task> tasks_;
};

const std::string kLocalSender(32u, 'a');
const std::string kPeerB(32u, 'b');
const std::string kPeerC(32u, 'c');
const std::string kPeerD(32u, 'd');

std::uint8_t key_fill(const std::string& identity, std::int64_t ordinal) {
  return static_cast<std::uint8_t>((static_cast<std::int64_t>(identity[0]) + ordinal) & 0xff);
}

std::vector<std::uint8_t> key_bytes(const std::string& identity, std::int64_t ordinal) {
  return std::vector<std::uint8_t>(32u, key_fill(identity, ordinal));
}

RTCMediaKeyGeneration generation_key(const std::string& identity, std::int64_t key_generation) {
  RTCMediaKeyGeneration key;
  key.key_generation = key_generation;
  key.key_index = static_cast<std::int32_t>(key_generation % 16);
  key.key = base64_encode(key_bytes(identity, key_generation));
  return key;
}

RTCMediaKeysResource generation_resource(
    std::optional<std::int64_t> sender_generation,
    const std::vector<std::pair<std::string, std::int64_t>>& receivers) {
  RTCMediaKeysResource res;
  res.connection_id = "conn_e2ee";
  res.connection_generation = 3;
  res.media_encryption = "e2ee";
  res.key_model = "generation";
  res.root_version = "rv_1";
  res.issued_at = "2026-12-08T12:00:00Z";
  if (sender_generation.has_value()) {
    RTCMediaKeySender sender;
    sender.publisher_identity = kLocalSender;
    sender.current_key = generation_key(kLocalSender, *sender_generation);
    res.sender = sender;
  }
  for (const auto& receiver : receivers) {
    RTCMediaKeyReceiver recv;
    recv.publication_id = "pub_" + receiver.first.substr(0u, 1u);
    recv.publisher_identity = receiver.first;
    recv.current_key = generation_key(receiver.first, receiver.second);
    res.receivers.push_back(recv);
  }
  return res;
}

// Records sink calls like OrderedMediaKeySink and throws on demand: like an upstream LiveKit call
// that fails (std::runtime_error) or an application sink that refuses (OneSayError).
class FailingMediaKeySink final : public MediaKeySink {
 public:
  enum class Mode { kNone, kRuntimeError, kRetryableOneSayError, kSampleRefusal };

  void install_media_key(
      const std::vector<std::uint8_t>& key_data,
      const std::string& participant_identity,
      int key_index) override {
    record(OrderedMediaKeySink::Event{false, participant_identity, key_index, key_data});
    fail(install_mode.load());
  }

  void activate_sender_key_index(int key_index, const std::string& participant_identity) override {
    record(OrderedMediaKeySink::Event{true, participant_identity, key_index, {}});
    fail(activate_mode.load());
  }

  std::vector<OrderedMediaKeySink::Event> take() {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<OrderedMediaKeySink::Event> out = std::move(events_);
    events_.clear();
    return out;
  }

  std::atomic<Mode> install_mode{Mode::kNone};
  std::atomic<Mode> activate_mode{Mode::kNone};

 private:
  void record(OrderedMediaKeySink::Event event) {
    std::lock_guard<std::mutex> lock(mu_);
    events_.push_back(std::move(event));
  }

  static void fail(Mode mode) {
    switch (mode) {
      case Mode::kNone:
        return;
      case Mode::kRuntimeError:
        throw std::runtime_error("upstream LiveKit call failed");
      case Mode::kRetryableOneSayError:
        throw OneSayError::network("sink is busy", true);
      case Mode::kSampleRefusal:
        // The Quickstart sample sink's refusal on a client-sdk-cpp build without the setKeyIndex fix.
        throw onesay::control::OneSayError(onesay::control::generated::ErrorCode::ResourceStateInvalid,
            "resource_state_invalid", 0, "sdk.rtc_encryption",
            "This LiveKit C++ SDK build cannot set the sender key index.");
    }
  }

  std::mutex mu_;
  std::vector<OrderedMediaKeySink::Event> events_;
};

MediaKeyControllerConfig media_key_config(
    const std::shared_ptr<MediaKeySink>& sink,
    std::function<RTCMediaKeysResource()> read,
    ManualDefer& defer) {
  MediaKeyControllerConfig cfg;
  cfg.connection_id = "conn_e2ee";
  cfg.room_id = "rm_e2ee";
  cfg.connection_generation = 3;
  cfg.read = std::move(read);
  cfg.sink = sink;
  cfg.defer = defer.hook();
  return cfg;
}

bool is_install(const OrderedMediaKeySink::Event& event, const std::string& identity, std::int64_t ordinal) {
  return !event.activation && event.identity == identity
      && event.key_index == static_cast<int>(ordinal % 16) && event.key == key_bytes(identity, ordinal);
}

bool is_activation(const OrderedMediaKeySink::Event& event, const std::string& identity, int key_index) {
  return event.activation && event.identity == identity && event.key_index == key_index && event.key.empty();
}

// True when refresh() refuses the resource fail-closed with zero sink calls and nothing deferred.
bool refuses_media_keys(const RTCMediaKeysResource& res) {
  ManualDefer defer;
  auto sink = std::make_shared<OrderedMediaKeySink>();
  MediaKeyController ctrl(media_key_config(sink, [res]() { return res; }, defer));
  bool refused = false;
  try {
    ctrl.refresh();
  } catch (const OneSayError& err) {
    refused = err.type() == "sdk.rtc_encryption" && err.raw_code() == "resource_state_invalid"
        && !err.retryable();
  }
  return refused && sink->size() == 0u && defer.pending() == 0u;
}

std::vector<std::uint8_t> notice_bytes(const std::string& json) {
  return std::vector<std::uint8_t>(json.begin(), json.end());
}

std::string rotation_notice(
    const std::string& publisher,
    const std::string& key_generation_literal,
    const std::string& room_id = "rm_e2ee",
    const std::string& reason = "publisher_joined") {
  return R"({"v":1,"room_id":")" + room_id + R"(","publisher_identity":")" + publisher +
         R"(","key_generation":)" + key_generation_literal + R"(,"reason":")" + reason + R"("})";
}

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

ONESAY_TEST("rtc_media_key_controller_generation_receivers_first_sender_last_then_one_activation") {
  ManualDefer defer;
  auto sink = std::make_shared<OrderedMediaKeySink>();
  std::atomic<int> reads{0};
  const RTCMediaKeysResource res = generation_resource(2, {{kPeerB, 0}, {kPeerC, 5}});
  MediaKeyController ctrl(media_key_config(sink, [&reads, res]() {
    reads.fetch_add(1);
    return res;
  }, defer));

  ctrl.refresh();
  ONESAY_CHECK_EQ(reads.load(), 1);
  const auto events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{4});
  ONESAY_CHECK(is_install(events[0], kPeerB, 0));
  ONESAY_CHECK(is_install(events[1], kPeerC, 5));
  ONESAY_CHECK(is_install(events[2], kLocalSender, 2));
  ONESAY_CHECK(is_activation(events[3], kLocalSender, 2));
  ONESAY_CHECK(ctrl.active_sender_key_index() == std::optional<int>(2));
  // Join-time keys only: a successful refresh defers nothing (no polling).
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});

  // A local track published after the refresh gets the active sender key index again.
  ctrl.on_local_track_published();
  const auto republished = sink->take();
  ONESAY_CHECK_EQ(republished.size(), std::size_t{1});
  ONESAY_CHECK(is_activation(republished[0], kLocalSender, 2));

  // Subscribe-only connection: receivers only, no activation.
  {
    ManualDefer rx_defer;
    auto rx_sink = std::make_shared<OrderedMediaKeySink>();
    const RTCMediaKeysResource rx = generation_resource(std::nullopt, {{kPeerB, 17}});
    MediaKeyController rx_ctrl(media_key_config(rx_sink, [rx]() { return rx; }, rx_defer));
    rx_ctrl.refresh();
    const auto rx_events = rx_sink->take();
    ONESAY_CHECK_EQ(rx_events.size(), std::size_t{1});
    ONESAY_CHECK(is_install(rx_events[0], kPeerB, 17));
    ONESAY_CHECK(!rx_ctrl.active_sender_key_index().has_value());
  }

  // Control client read: GET /v1/rtc/connections/{connection_id}/media-keys in the generation model.
  {
    const std::string body =
        R"({"data":{"connection_id":"conn_e2ee","connection_generation":3,"media_encryption":"e2ee","key_model":"generation","root_version":"rv_1","issued_at":"2026-12-08T12:00:00Z","sender":{"publisher_identity":")" +
        kLocalSender + R"(","current_key":{"key_generation":18,"key_index":2,"key":")" +
        base64_encode(key_bytes(kLocalSender, 18)) +
        R"("}},"receivers":[{"publication_id":"pub_b","publisher_identity":")" + kPeerB +
        R"(","current_key":{"key_generation":0,"key_index":0,"key":")" + base64_encode(key_bytes(kPeerB, 0)) +
        R"("}}]}})";
    auto transport = std::make_shared<ScriptedTransport>([body](const HttpRequest&) {
      return HttpResponse{200, {}, body};
    });
    ControlClientConfig cc_cfg;
    cc_cfg.bearer_token = "user_bearer_token";
    cc_cfg.transport = transport;
    ManualDefer cc_defer;
    auto cc_sink = std::make_shared<OrderedMediaKeySink>();
    MediaKeyControllerConfig cfg;
    cfg.connection_id = "conn_e2ee";
    cfg.room_id = "rm_e2ee";
    cfg.connection_generation = 3;
    cfg.control_client = std::make_shared<ControlClient>(cc_cfg);
    cfg.sink = cc_sink;
    cfg.defer = cc_defer.hook();
    MediaKeyController cc_ctrl(cfg);
    cc_ctrl.refresh();
    const auto cc_events = cc_sink->take();
    ONESAY_CHECK_EQ(cc_events.size(), std::size_t{3});
    ONESAY_CHECK(is_install(cc_events[0], kPeerB, 0));
    ONESAY_CHECK(is_install(cc_events[1], kLocalSender, 18));
    ONESAY_CHECK(is_activation(cc_events[2], kLocalSender, 2));
    const auto reqs = transport->requests();
    ONESAY_CHECK_EQ(reqs.size(), std::size_t{1});
    ONESAY_CHECK_EQ(reqs[0].method, std::string("GET"));
    ONESAY_CHECK(reqs[0].url.find("/v1/rtc/connections/conn_e2ee/media-keys") != std::string::npos);
  }

  // After dispose: no sink call, no read, and refresh() refuses.
  ctrl.dispose();
  ctrl.on_local_track_published();
  ctrl.on_rotation_notice(notice_bytes(rotation_notice(kPeerC, "9")));
  ctrl.on_reconnected();
  ONESAY_CHECK_EQ(sink->size(), std::size_t{0});
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
  ONESAY_CHECK_THROWS(ctrl.refresh(), OneSayError);
  ONESAY_CHECK_EQ(reads.load(), 1);
}

ONESAY_TEST("rtc_media_key_controller_fails_closed_without_current_key_and_on_invalid_generation_resources") {
  const RTCMediaKeysResource valid = generation_resource(2, {{kPeerB, 0}, {kPeerC, 5}});
  ONESAY_CHECK(!refuses_media_keys(valid));

  // A generation response whose entries carry only legacy keys installs nothing and fails.
  {
    RTCMediaKeyEntry entry;
    entry.epoch = 1;
    entry.key_index = 1;
    entry.key = base64_encode(key_bytes(kPeerB, 1));
    entry.starts_at = "1970-01-01T00:00:30Z";
    entry.ends_at = "1970-01-01T00:01:00Z";
    RTCMediaKeysResource res = valid;
    for (auto& recv : res.receivers) {
      recv.current_key.reset();
      recv.keys = std::vector<RTCMediaKeyEntry>{entry};
    }
    res.sender->current_key.reset();
    res.sender->keys = std::vector<RTCMediaKeyEntry>{entry};
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[1].current_key.reset();
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.sender->current_key.reset();
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[1].current_key->key_index = 6;  // generation 5 lives in slot 5
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.sender->current_key->key_index = 3;
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.key_model = "epoch";
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[1].publisher_identity = kPeerB;
    res.receivers[1].current_key = generation_key(kPeerB, 5);
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.sender->publisher_identity = kPeerC;
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.connection_id = "conn_other";
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.connection_generation = 4;
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.media_encryption = "none";
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.issued_at = "2026-12-08 12:00:00";
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].current_key->key = base64_encode(std::vector<std::uint8_t>(31u, 0x01u));
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].current_key->key = base64_encode(std::vector<std::uint8_t>(33u, 0x01u));
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].current_key->key += "=";
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].current_key->key_generation = 9007199254740992LL;  // 2^53
    res.receivers[0].current_key->key_index = 0;
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].current_key->key_generation = -1;
    res.receivers[0].current_key->key_index = -1;
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].publisher_identity = std::string(32u, 'B');
    ONESAY_CHECK(refuses_media_keys(res));
  }
  {
    RTCMediaKeysResource res = valid;
    res.receivers[0].publisher_identity = "remote_peer";
    ONESAY_CHECK(refuses_media_keys(res));
  }

  // At most 64 receivers.
  const char* const hex = "0123456789abcdef";
  RTCMediaKeysResource crowded = generation_resource(2, {});
  for (int i = 0; i < 64; ++i) {
    const std::string identity = std::string(30u, 'e') + hex[i / 16] + hex[i % 16];
    RTCMediaKeyReceiver recv;
    recv.publisher_identity = identity;
    recv.current_key = generation_key(identity, i);
    crowded.receivers.push_back(recv);
  }
  ONESAY_CHECK(!refuses_media_keys(crowded));
  RTCMediaKeyReceiver extra;
  extra.publisher_identity = kPeerD;
  extra.current_key = generation_key(kPeerD, 0);
  crowded.receivers.push_back(extra);
  ONESAY_CHECK(refuses_media_keys(crowded));
}

ONESAY_TEST("rtc_media_key_controller_same_generations_install_nothing_and_receiver_bump_reinstalls_sender") {
  ManualDefer defer;
  auto sink = std::make_shared<OrderedMediaKeySink>();
  std::mutex res_mu;
  RTCMediaKeysResource current = generation_resource(2, {{kPeerB, 0}, {kPeerC, 5}});
  std::atomic<int> reads{0};
  std::function<void()> during_read;
  MediaKeyController ctrl(media_key_config(sink, [&]() {
    reads.fetch_add(1);
    if (during_read) during_read();
    std::lock_guard<std::mutex> lock(res_mu);
    return current;
  }, defer));

  ctrl.refresh();
  ONESAY_CHECK_EQ(sink->take().size(), std::size_t{4});

  // Same generations: nothing installed, nothing activated.
  ctrl.refresh();
  ONESAY_CHECK_EQ(sink->size(), std::size_t{0});

  // Receiver B rotates: B is installed, then the sender is re-installed and re-activated.
  {
    std::lock_guard<std::mutex> lock(res_mu);
    current = generation_resource(2, {{kPeerB, 1}, {kPeerC, 5}});
  }
  ctrl.refresh();
  auto events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{3});
  ONESAY_CHECK(is_install(events[0], kPeerB, 1));
  ONESAY_CHECK(is_install(events[1], kLocalSender, 2));
  ONESAY_CHECK(is_activation(events[2], kLocalSender, 2));

  // The sender rotates: the new sender key is installed and activated.
  {
    std::lock_guard<std::mutex> lock(res_mu);
    current = generation_resource(19, {{kPeerB, 1}, {kPeerC, 5}});
  }
  ctrl.refresh();
  events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{2});
  ONESAY_CHECK(is_install(events[0], kLocalSender, 19));
  ONESAY_CHECK(is_activation(events[1], kLocalSender, 3));
  ONESAY_CHECK(ctrl.active_sender_key_index() == std::optional<int>(3));
  ONESAY_CHECK_EQ(reads.load(), 4);

  // Single flight: a trigger arriving during a read joins it instead of reading again, and the
  // controller's lock is free while read runs.
  bool lock_free_during_read = false;
  during_read = [&ctrl, &lock_free_during_read]() {
    ctrl.on_reconnected();
    lock_free_during_read = ctrl.active_sender_key_index() == std::optional<int>(3);
  };
  ctrl.refresh();
  during_read = nullptr;
  ONESAY_CHECK(lock_free_during_read);
  ONESAY_CHECK_EQ(reads.load(), 5);
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{1});
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ONESAY_CHECK_EQ(reads.load(), 6);
  ONESAY_CHECK_EQ(sink->size(), std::size_t{0});
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
}

ONESAY_TEST("rtc_media_key_controller_rotation_notice_strict_parse_triggers_exactly_one_read") {
  ManualDefer defer;
  auto sink = std::make_shared<OrderedMediaKeySink>();
  std::mutex res_mu;
  RTCMediaKeysResource current = generation_resource(2, {{kPeerB, 0}, {kPeerC, 5}});
  std::atomic<int> reads{0};
  MediaKeyController ctrl(media_key_config(sink, [&]() {
    reads.fetch_add(1);
    std::lock_guard<std::mutex> lock(res_mu);
    return current;
  }, defer));
  ctrl.refresh();
  (void)sink->take();

  // Control rotates C to generation 6 and LiveKit delivers the server-origin notice.
  {
    std::lock_guard<std::mutex> lock(res_mu);
    current = generation_resource(2, {{kPeerB, 0}, {kPeerC, 6}});
  }
  ctrl.on_rotation_notice(notice_bytes(rotation_notice(kPeerC, "6", "rm_e2ee", "member_revoked")));
  ONESAY_CHECK_EQ(reads.load(), 1);
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{1});
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ONESAY_CHECK_EQ(reads.load(), 2);
  const auto events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{3});
  ONESAY_CHECK(is_install(events[0], kPeerC, 6));
  ONESAY_CHECK(is_install(events[1], kLocalSender, 2));
  ONESAY_CHECK(is_activation(events[2], kLocalSender, 2));

  const std::string c_id = kPeerC;
  const std::vector<std::string> ignored = {
      rotation_notice(kPeerC, "6"),
      rotation_notice(kPeerC, "4"),
      rotation_notice(kPeerC, "7", "rm_other"),
      rotation_notice(kPeerC, "7", "rm_e2ee", "rotated"),
      rotation_notice(kPeerC, "true"),
      rotation_notice(kPeerC, "7.0"),
      rotation_notice(kPeerC, "\"7\""),
      rotation_notice(kPeerC, "-1"),
      rotation_notice(kPeerC, "9007199254740992"),
      rotation_notice(std::string(32u, 'C'), "7"),
      rotation_notice("remote_peer", "7"),
      R"({"v":1,"room_id":"rm_e2ee","publisher_identity":")" + c_id +
          R"(","key_generation":7,"reason":"publisher_joined","extra":1})",
      R"({"v":1,"room_id":"rm_e2ee","publisher_identity":")" + c_id + R"(","key_generation":7})",
      R"({"v":2,"room_id":"rm_e2ee","publisher_identity":")" + c_id +
          R"(","key_generation":7,"reason":"publisher_joined"})",
      R"({"v":1,"v":1,"room_id":"rm_e2ee","publisher_identity":")" + c_id + R"(","key_generation":7})",
      R"({"v":1,"room_id":"rm_e2ee","room_id":"rm_e2ee","publisher_identity":")" + c_id +
          R"(","key_generation":7,"reason":"publisher_joined"})",
      R"({"v":1,"room_id":"rm_e2ee","publisher_identity":")" + c_id +
          R"(","key_generation":{"n":7},"reason":"publisher_joined"})",
      R"([1,2,3])",
      R"({"v":1,)",
      "",
      rotation_notice(kPeerC, "7") + std::string(600u, ' '),
  };
  for (const auto& payload : ignored) {
    ctrl.on_rotation_notice(notice_bytes(payload));
  }
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
  ONESAY_CHECK_EQ(reads.load(), 2);

  // Track subscriptions: a known peer or a foreign identity is ignored; an unknown publisher self-heals once.
  ctrl.on_track_subscribed(kPeerB);
  ctrl.on_track_subscribed("Remote");
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
  ctrl.on_track_subscribed(kPeerD);
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ONESAY_CHECK_EQ(reads.load(), 3);

  // Subscribe-only connection: a notice about its own identity is ignored.
  {
    ManualDefer rx_defer;
    auto rx_sink = std::make_shared<OrderedMediaKeySink>();
    std::atomic<int> rx_reads{0};
    const RTCMediaKeysResource rx = generation_resource(std::nullopt, {{kPeerB, 0}});
    MediaKeyControllerConfig cfg = media_key_config(rx_sink, [&rx_reads, rx]() {
      rx_reads.fetch_add(1);
      return rx;
    }, rx_defer);
    cfg.local_identity = []() { return kLocalSender; };
    MediaKeyController rx_ctrl(cfg);
    rx_ctrl.refresh();
    rx_ctrl.on_rotation_notice(notice_bytes(rotation_notice(kLocalSender, "9")));
    ONESAY_CHECK_EQ(rx_defer.pending(), std::size_t{0});
    rx_ctrl.on_rotation_notice(notice_bytes(rotation_notice(kPeerB, "1", "rm_e2ee", "permission_downgraded")));
    ONESAY_CHECK(rx_defer.run_all() == std::vector<long long>{0});
    ONESAY_CHECK_EQ(rx_reads.load(), 2);
  }
}

ONESAY_TEST("rtc_media_key_controller_legacy_epochs_receivers_first_sender_reversed_current_activated") {
  // Variable fractional-second RFC 3339 parsing.
  const auto t_base = parse_iso8601_unix_ms("2026-12-08T12:00:00Z");
  const auto t_frac1 = parse_iso8601_unix_ms("2026-12-08T12:00:00.5Z");
  const auto t_frac6 = parse_iso8601_unix_ms("2026-12-08T12:00:00.500000+00:00");
  ONESAY_CHECK(t_base.has_value() && t_frac1.has_value() && t_frac6.has_value());
  ONESAY_CHECK_EQ(*t_frac1 - *t_base, 500LL);
  ONESAY_CHECK_EQ(*t_frac6, *t_frac1);
  ONESAY_CHECK_EQ(*t_base % 30000LL, 0LL);
  const std::int64_t epoch = *t_base / 30000LL;

  const auto legacy_entry = [](const std::string& identity, std::int64_t e, const char* starts, const char* ends) {
    RTCMediaKeyEntry entry;
    entry.epoch = e;
    entry.key_index = static_cast<std::int32_t>(e % 16);
    entry.key = base64_encode(key_bytes(identity, e));
    entry.starts_at = starts;
    entry.ends_at = ends;
    return entry;
  };
  const auto legacy_resource = [&legacy_entry, epoch](const char* valid_until) {
    RTCMediaKeysResource res;
    res.connection_id = "conn_e2ee";
    res.connection_generation = 3;
    res.media_encryption = "e2ee";
    res.root_version = "rv_1";
    res.issued_at = "2026-12-08T12:00:10Z";
    res.expires_at = std::string(valid_until);
    RTCMediaKeySender sender;
    sender.publisher_identity = kLocalSender;
    sender.keys = std::vector<RTCMediaKeyEntry>{
        legacy_entry(kLocalSender, epoch, "2026-12-08T12:00:00Z", "2026-12-08T12:00:30Z"),
        legacy_entry(kLocalSender, epoch + 1, "2026-12-08T12:00:30Z", "2026-12-08T12:01:00Z")};
    res.sender = sender;
    RTCMediaKeyReceiver recv;
    recv.publication_id = "pub_b";
    recv.publisher_identity = kPeerB;
    recv.keys = std::vector<RTCMediaKeyEntry>{
        legacy_entry(kPeerB, epoch, "2026-12-08T12:00:00Z", "2026-12-08T12:00:30Z"),
        legacy_entry(kPeerB, epoch + 1, "2026-12-08T12:00:30Z", "2026-12-08T12:01:00Z")};
    res.receivers.push_back(recv);
    return res;
  };

  ManualDefer defer;
  auto sink = std::make_shared<OrderedMediaKeySink>();
  const RTCMediaKeysResource res = legacy_resource("2026-12-08T12:01:00Z");
  MediaKeyController ctrl(media_key_config(sink, [res]() { return res; }, defer));
  ctrl.refresh();
  const auto events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{5});
  ONESAY_CHECK(is_install(events[0], kPeerB, epoch));
  ONESAY_CHECK(is_install(events[1], kPeerB, epoch + 1));
  ONESAY_CHECK(is_install(events[2], kLocalSender, epoch + 1));
  ONESAY_CHECK(is_install(events[3], kLocalSender, epoch));
  ONESAY_CHECK(is_activation(events[4], kLocalSender, static_cast<int>(epoch % 16)));
  ctrl.refresh();
  ONESAY_CHECK_EQ(sink->size(), std::size_t{0});
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});

  ONESAY_CHECK(refuses_media_keys(legacy_resource("2026-12-08T12:01:20Z")));  // window above 60 s
  ONESAY_CHECK(refuses_media_keys(legacy_resource("2026-12-08T12:00:10Z")));  // window not after issue
  {
    RTCMediaKeysResource bad = legacy_resource("2026-12-08T12:01:00Z");
    bad.expires_at.reset();
    ONESAY_CHECK(refuses_media_keys(bad));
  }
  {
    RTCMediaKeysResource bad = legacy_resource("2026-12-08T12:01:00Z");
    (*bad.receivers[0].keys)[1].starts_at = "2026-12-08T12:00:31Z";
    ONESAY_CHECK(refuses_media_keys(bad));
  }
  {
    RTCMediaKeysResource bad = legacy_resource("2026-12-08T12:01:00Z");
    (*bad.sender->keys)[0] = legacy_entry(kLocalSender, epoch - 1, "2026-12-08T11:59:30Z", "2026-12-08T12:00:00Z");
    ONESAY_CHECK(refuses_media_keys(bad));
  }
  {
    RTCMediaKeysResource bad = legacy_resource("2026-12-08T12:01:00Z");
    bad.receivers[0].keys->push_back(
        legacy_entry(kPeerB, epoch + 2, "2026-12-08T12:01:00Z", "2026-12-08T12:01:30Z"));
    ONESAY_CHECK(refuses_media_keys(bad));
  }
}

ONESAY_TEST("rtc_media_key_controller_one_shot_backoff_failed_once_bounded_self_heal_and_no_polling") {
  ManualDefer defer;
  auto sink = std::make_shared<OrderedMediaKeySink>();
  std::atomic<int> reads{0};
  std::atomic<int> mode{0};  // 0 serves keys, 1 retryable failure, 2 non-retryable failure
  std::vector<std::string> failures;
  const RTCMediaKeysResource res = generation_resource(2, {{kPeerB, 0}});
  MediaKeyControllerConfig cfg = media_key_config(sink, [&reads, &mode, res]() {
    reads.fetch_add(1);
    if (mode.load() == 1) throw OneSayError::network("media key read failed", true);
    if (mode.load() == 2) throw OneSayError::invalid_input("media key read refused");
    return res;
  }, defer);
  cfg.failed = [&failures](const OneSayError& err) { failures.push_back(err.type()); };
  MediaKeyController ctrl(cfg);
  ctrl.refresh();
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});

  // refresh() raises the read's error and defers nothing.
  mode = 1;
  ONESAY_CHECK_THROWS(ctrl.refresh(), OneSayError);
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
  ONESAY_CHECK(failures.empty());

  // A retryable background failure retries once after 1, 2, 4, 8 and 16 s, then reports once.
  ctrl.on_reconnected();
  ONESAY_CHECK(defer.run_all() == (std::vector<long long>{0, 1000, 0, 2000, 0, 4000, 0, 8000, 0, 16000, 0}));
  ONESAY_CHECK_EQ(reads.load(), 8);
  ONESAY_CHECK_EQ(failures.size(), std::size_t{1});
  ONESAY_CHECK_EQ(failures[0], std::string("sdk.network"));

  // A non-retryable failure reports once without a retry.
  mode = 2;
  ctrl.on_reconnected();
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ONESAY_CHECK_EQ(failures.size(), std::size_t{2});
  ONESAY_CHECK_EQ(failures[1], std::string("sdk.invalid_input"));

  // Recovery reads once and defers nothing afterwards.
  mode = 0;
  ctrl.on_reconnected();
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ONESAY_CHECK_EQ(reads.load(), 10);
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});

  // Encryption errors self-heal with bounded backoff and stop after five reads without progress.
  ctrl.on_encryption_error(kPeerB);
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ctrl.on_encryption_error();
  ONESAY_CHECK(defer.run_all() == (std::vector<long long>{1000, 0}));
  ctrl.on_encryption_error();
  ONESAY_CHECK(defer.run_all() == (std::vector<long long>{2000, 0}));
  ctrl.on_encryption_error();
  ONESAY_CHECK(defer.run_all() == (std::vector<long long>{4000, 0}));
  ctrl.on_encryption_error();
  ONESAY_CHECK(defer.run_all() == (std::vector<long long>{8000, 0}));
  ctrl.on_encryption_error();
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
  ONESAY_CHECK_EQ(reads.load(), 15);
  ONESAY_CHECK_EQ(failures.size(), std::size_t{2});
  ONESAY_CHECK_EQ(sink->take().size(), std::size_t{3});

  // dispose cancels a pending one-shot retry.
  mode = 1;
  ctrl.on_reconnected();
  ONESAY_CHECK_EQ(defer.run_next(), 0LL);
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{1});
  ctrl.dispose();
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});

  // The default one-shot deferral runs a background refresh on its own thread; destruction waits for it.
  {
    auto real_sink = std::make_shared<OrderedMediaKeySink>();
    std::mutex real_mu;
    std::condition_variable real_cv;
    int real_reads = 0;
    const RTCMediaKeysResource real_res = generation_resource(2, {{kPeerB, 0}});
    MediaKeyControllerConfig real_cfg;
    real_cfg.connection_id = "conn_e2ee";
    real_cfg.room_id = "rm_e2ee";
    real_cfg.connection_generation = 3;
    real_cfg.sink = real_sink;
    real_cfg.read = [&real_mu, &real_cv, &real_reads, real_res]() {
      {
        std::lock_guard<std::mutex> lock(real_mu);
        ++real_reads;
      }
      real_cv.notify_all();
      return real_res;
    };
    MediaKeyController real_ctrl(real_cfg);
    real_ctrl.refresh();
    real_ctrl.on_reconnected();
    std::unique_lock<std::mutex> lock(real_mu);
    ONESAY_CHECK(real_cv.wait_for(lock, std::chrono::seconds(30), [&real_reads]() { return real_reads >= 2; }));
  }
}

ONESAY_TEST("rtc_media_key_controller_maps_sink_exceptions_to_non_retryable_rtc_encryption") {
  using Mode = FailingMediaKeySink::Mode;
  const std::string install_refused = "LiveKit did not install the RTC media key.";
  const std::string activation_refused = "LiveKit did not activate the RTC sender key index.";
  const std::string sample_refusal = "This LiveKit C++ SDK build cannot set the sender key index.";
  // The OneSayError refresh() throws; type is "returned" or "not a OneSayError" otherwise.
  struct RefreshError {
    std::string type{};
    std::string raw_code{};
    std::string message{};
    bool retryable{false};
  };
  const auto refresh_error = [](MediaKeyController& ctrl) {
    try {
      ctrl.refresh();
    } catch (const OneSayError& err) {
      return RefreshError{err.type(), err.raw_code(), err.message(), err.retryable()};
    } catch (...) {
      return RefreshError{"not a OneSayError", {}, {}, false};
    }
    return RefreshError{"returned", {}, {}, false};
  };
  const auto is_refusal = [](const RefreshError& error, const std::string& message) {
    return error.type == "sdk.rtc_encryption" && error.raw_code == "resource_state_invalid"
        && error.message == message && !error.retryable;
  };

  ManualDefer defer;
  auto sink = std::make_shared<FailingMediaKeySink>();
  int reads = 0;
  RTCMediaKeysResource current = generation_resource(2, {{kPeerB, 0}});
  std::vector<std::string> failures;
  MediaKeyControllerConfig cfg = media_key_config(sink, [&reads, &current]() {
    ++reads;
    return current;
  }, defer);
  cfg.failed = [&failures](const OneSayError& err) {
    failures.push_back(err.type() + (err.retryable() ? " retryable" : ""));
  };
  MediaKeyController ctrl(cfg);

  // Join: an upstream exception from the activation fails refresh() with a non-retryable
  // sdk.rtc_encryption whose fixed message carries none of the upstream text; nothing is deferred.
  sink->activate_mode = Mode::kRuntimeError;
  ONESAY_CHECK(is_refusal(refresh_error(ctrl), activation_refused));
  ONESAY_CHECK(!ctrl.active_sender_key_index().has_value());
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{0});
  ONESAY_CHECK(failures.empty());
  auto events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{3});
  ONESAY_CHECK(is_install(events[0], kPeerB, 0));
  ONESAY_CHECK(is_install(events[1], kLocalSender, 2));
  ONESAY_CHECK(is_activation(events[2], kLocalSender, 2));

  // The sender key did not count as installed: the next refresh installs and activates it again.
  sink->activate_mode = Mode::kNone;
  ctrl.refresh();
  events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{2});
  ONESAY_CHECK(is_install(events[0], kLocalSender, 2));
  ONESAY_CHECK(is_activation(events[1], kLocalSender, 2));
  ONESAY_CHECK(ctrl.active_sender_key_index() == std::optional<int>(2));

  // Join: an upstream exception from an install is mapped the same way.
  current = generation_resource(2, {{kPeerB, 1}});
  sink->install_mode = Mode::kRuntimeError;
  ONESAY_CHECK(is_refusal(refresh_error(ctrl), install_refused));
  ONESAY_CHECK_EQ(sink->take().size(), std::size_t{1});

  // Background: the mapped error reports failed once and retries nothing.
  ctrl.on_reconnected();
  ONESAY_CHECK(defer.run_all() == std::vector<long long>{0});
  ONESAY_CHECK_EQ(failures.size(), std::size_t{1});
  ONESAY_CHECK_EQ(failures[0], std::string("sdk.rtc_encryption"));
  ONESAY_CHECK_EQ(reads, 4);
  ONESAY_CHECK_EQ(sink->take().size(), std::size_t{1});

  // A OneSayError from the sink keeps its own retryability: one-shot backoff, then recovery.
  sink->install_mode = Mode::kRetryableOneSayError;
  const RefreshError busy = refresh_error(ctrl);
  ONESAY_CHECK_EQ(busy.type, std::string("sdk.network"));
  ONESAY_CHECK(busy.retryable);
  ctrl.on_reconnected();
  ONESAY_CHECK_EQ(defer.run_next(), 0LL);
  ONESAY_CHECK_EQ(defer.pending(), std::size_t{1});
  sink->install_mode = Mode::kNone;
  ONESAY_CHECK(defer.run_all() == (std::vector<long long>{1000, 0}));
  ONESAY_CHECK_EQ(failures.size(), std::size_t{1});
  events = sink->take();
  ONESAY_CHECK_EQ(events.size(), std::size_t{5});
  ONESAY_CHECK(is_install(events[2], kPeerB, 1));
  ONESAY_CHECK(is_install(events[3], kLocalSender, 2));
  ONESAY_CHECK(is_activation(events[4], kLocalSender, 2));

  // on_local_track_published() runs inside a RoomDelegate callback: it reports, never throws.
  sink->activate_mode = Mode::kRuntimeError;
  ctrl.on_local_track_published();
  ONESAY_CHECK_EQ(failures.size(), std::size_t{2});
  ONESAY_CHECK_EQ(failures[1], std::string("sdk.rtc_encryption"));
  ONESAY_CHECK_EQ(sink->take().size(), std::size_t{1});

  // The Quickstart sample's refusal: a connection that publishes fails at refresh() before it
  // publishes; a subscribe-only connection installs its receivers and works.
  {
    ManualDefer sample_defer;
    auto sample_sink = std::make_shared<FailingMediaKeySink>();
    sample_sink->activate_mode = Mode::kSampleRefusal;
    const RTCMediaKeysResource publishing = generation_resource(2, {{kPeerB, 0}});
    MediaKeyController publisher(media_key_config(sample_sink, [publishing]() { return publishing; }, sample_defer));
    ONESAY_CHECK(is_refusal(refresh_error(publisher), sample_refusal));
    ONESAY_CHECK(!publisher.active_sender_key_index().has_value());
    ONESAY_CHECK_EQ(sample_sink->take().size(), std::size_t{3});

    const RTCMediaKeysResource subscribe_only = generation_resource(std::nullopt, {{kPeerB, 0}, {kPeerC, 5}});
    MediaKeyController subscriber(media_key_config(sample_sink, [subscribe_only]() { return subscribe_only; }, sample_defer));
    subscriber.refresh();
    events = sample_sink->take();
    ONESAY_CHECK_EQ(events.size(), std::size_t{2});
    ONESAY_CHECK(is_install(events[0], kPeerB, 0));
    ONESAY_CHECK(is_install(events[1], kPeerC, 5));
    ONESAY_CHECK(!subscriber.active_sender_key_index().has_value());
    ONESAY_CHECK_EQ(sample_defer.pending(), std::size_t{0});
  }
}

ONESAY_TEST("rtc_media_key_rotation_packet_filter_requires_server_origin_reliable_topic_and_size") {
  ONESAY_CHECK(is_media_key_rotation_packet(false, true, kMediaKeyRotationTopic, 1u));
  ONESAY_CHECK(is_media_key_rotation_packet(false, true, "onesay.e2ee.rotate", 512u));
  ONESAY_CHECK(!is_media_key_rotation_packet(true, true, kMediaKeyRotationTopic, 100u));    // peer publishData
  ONESAY_CHECK(!is_media_key_rotation_packet(false, false, kMediaKeyRotationTopic, 100u));  // LOSSY
  ONESAY_CHECK(!is_media_key_rotation_packet(false, true, "onesay.e2ee.rotate.v2", 100u));
  ONESAY_CHECK(!is_media_key_rotation_packet(false, true, "", 100u));
  ONESAY_CHECK(!is_media_key_rotation_packet(false, true, kMediaKeyRotationTopic, 0u));
  ONESAY_CHECK(!is_media_key_rotation_packet(false, true, kMediaKeyRotationTopic, 513u));

  ONESAY_CHECK_EQ(kE2eeKeyringSize, 16);
  ONESAY_CHECK(kMediaKeyRotationTopic == std::string_view("onesay.e2ee.rotate"));
  ONESAY_CHECK(kMediaKeyBackoffMs == (std::array<int, 6>{1000, 2000, 4000, 8000, 16000, 30000}));
  ONESAY_CHECK_EQ(kMediaKeyMaxBackoffRetries, 5);
  ONESAY_CHECK_EQ(kMediaKeyMaxReceivers, std::size_t{64});
  ONESAY_CHECK_EQ(kMediaKeyMaxRotationNoticeBytes, std::size_t{512});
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
