#include "test_framework.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "onesay/control/client.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_spec.hpp"
#include "onesay/control/idempotency.hpp"
#include "onesay/control/json.hpp"
#include "onesay/control/transport.hpp"

namespace {

using namespace onesay::control;
using namespace onesay::control::generated;

class MockTransport final : public HttpTransport {
 public:
  using Handler = std::function<HttpResponse(const HttpRequest&)>;

  explicit MockTransport(Handler handler) : handler_(std::move(handler)) {}

  HttpResponse send(const HttpRequest& request) override {
    {
      std::lock_guard<std::mutex> lock(mu_);
      requests_.push_back(request);
    }
    return handler_(request);
  }

  std::vector<HttpRequest> requests() const {
    std::lock_guard<std::mutex> lock(mu_);
    return requests_;
  }

 private:
  Handler handler_;
  mutable std::mutex mu_;
  std::vector<HttpRequest> requests_;
};

std::string http_response(int status, const std::string& reason, const std::string& body,
                          const std::vector<std::pair<std::string, std::string>>& extra_headers = {}) {
  std::ostringstream oss;
  oss << "HTTP/1.1 " << status << " " << reason << "\r\n";
  oss << "Content-Type: application/json\r\n";
  oss << "Content-Length: " << body.size() << "\r\n";
  for (const auto& [k, v] : extra_headers) {
    oss << k << ": " << v << "\r\n";
  }
  oss << "Connection: close\r\n\r\n" << body;
  return oss.str();
}

std::string build_fake_server_key(const std::string& prefix_part) {
  return std::string("osp_") + prefix_part + "_" + std::string(16u, 'k');
}

} // namespace

ONESAY_TEST("control_client_rejects_osp_keys_and_whitespace_everywhere") {
  const std::string fake_live = build_fake_server_key("live");
  const std::string fake_upper = "OSP_LIVE_" + std::string(16u, 'K');

  ONESAY_CHECK(is_forbidden_server_api_key(fake_live));
  ONESAY_CHECK(is_forbidden_server_api_key(fake_upper));
  ONESAY_CHECK(is_forbidden_server_api_key("Bearer " + fake_live));
  ONESAY_CHECK(is_forbidden_server_api_key("  bearer   BEARER  " + fake_live + "  "));
  ONESAY_CHECK(!is_forbidden_server_api_key("user_short_lived_token"));

  // Rejected at ControlClient construction.
  {
    ControlClientConfig cfg;
    cfg.bearer_token = fake_live;
    ONESAY_CHECK_THROWS(ControlClient{cfg}, OneSayError);
  }
  {
    ControlClientConfig cfg;
    cfg.bearer_token = "  Bearer   bearer   " + fake_upper;
    ONESAY_CHECK_THROWS(ControlClient{cfg}, OneSayError);
  }
  {
    ControlClientConfig cfg;
    cfg.bearer_token = "user_token with_internal_space";
    ONESAY_CHECK_THROWS(ControlClient{cfg}, OneSayError);
  }
  {
    ControlClientConfig cfg;
    cfg.bearer_token = "user_token\r\nInjected: 1";
    ONESAY_CHECK_THROWS(ControlClient{cfg}, OneSayError);
  }

  // Rejected on every token_provider() invocation.
  auto mock = std::make_shared<MockTransport>([](const HttpRequest&) {
    return HttpResponse{200, {}, R"({"data":[]})"};
  });
  ControlClientConfig dyn_cfg;
  dyn_cfg.transport = mock;
  dyn_cfg.token_provider = [&fake_live]() { return "Bearer BEARER " + fake_live; };
  ControlClient dyn_client(dyn_cfg);
  ONESAY_CHECK_THROWS(dyn_client.list_my_devices(), OneSayError);
  ONESAY_CHECK_EQ(mock->requests().size(), static_cast<std::size_t>(0u));

  // ServerClient explicitly permits osp_* keys and still rejects internal whitespace.
  ServerClientConfig srv_cfg;
  srv_cfg.api_key = fake_live;
  srv_cfg.transport = mock;
  ServerClient server_client(srv_cfg);
  const auto res = server_client.list_my_devices();
  ONESAY_CHECK_EQ(res.status_code, 200);
  ONESAY_CHECK_EQ(mock->requests().size(), static_cast<std::size_t>(1u));
  // requests() returns a copy and find_header() a view into it: keep the copy alive while the view is read.
  const auto sent = mock->requests();
  const auto auth = sent[0].find_header("Authorization");
  ONESAY_CHECK(auth.has_value());
  ONESAY_CHECK_EQ(std::string(*auth), "Bearer " + fake_live);

  ServerClientConfig bad_srv;
  bad_srv.api_key = "osp_live bad whitespace";
  ONESAY_CHECK_THROWS(ServerClient{bad_srv}, OneSayError);
}

ONESAY_TEST("control_client_protocol_digest_gating_and_anonymous_and_204") {
  auto mock = std::make_shared<MockTransport>([](const HttpRequest& req) {
    if (req.url.find("/v1/agent-calls/join") != std::string::npos) {
      return HttpResponse{
          200,
          {{"X-OneSay-Request-ID", "req_guest_1"}},
          R"({"data":{"agent_call_link_id":"acl_1","room_id":"rm_1","connection_id":"conn_1","participant_id":"p_1","service_kind":"voice","connection_generation":1,"state":"active","expires_at":"2026-12-08T13:00:00Z","rejoin_secret":"rjs_val_1","connection_material":{"type":"livekit","server_url":"wss://realtime.onesay.com","access_token":"tok_1","expires_at":"2026-12-08T13:00:00Z"},"capabilities":{"audio":true,"data_packets":true,"data_tracks":false,"e2ee":false},"microphone_publication":{"publication_id":"pub_1","binding_material":{"type":"livekit","bind_handle":"bh_1","expires_at":"2026-12-08T13:00:00Z"}}}})",
      };
    }
    if (req.url.find("/revoke") != std::string::npos) {
      return HttpResponse{204, {{"X-OneSay-Request-ID", "req_rev_204"}}, ""};
    }
    if (req.url.find("/v1/devices/dev_1/agent-calls") != std::string::npos) {
      return HttpResponse{200, {}, R"({"data":[]})"};
    }
    if (req.url.find("/v1/me/devices") != std::string::npos) {
      return HttpResponse{200, {}, R"({"data":[]})"};
    }
    if (req.url.find("/v1/agent-definitions") != std::string::npos) {
      return HttpResponse{200, {{"X-OneSay-Request-ID", "req_ad_1"}}, R"({"data":[]})"};
    }
    return HttpResponse{200, {}, R"({"data":{"connection_id":"conn_1","room_id":"rm_1","state":"active"}})"};
  });

  ControlClientConfig cfg;
  cfg.bearer_token = "short_lived_client_token";
  cfg.transport = mock;
  ControlClient client(cfg);
  ONESAY_CHECK_EQ(client.resolved_registry_digest().size(), static_cast<std::size_t>(64u));

  // 1. Explicit unserved protocol must be rejected fail-closed: the provisional one after
  //    the newest served (8 while 5, 6 and 7 are served), or 99.
  {
    int unserved = 0;
    for (int version = 1; version <= 32 && unserved == 0; ++version) {
      const auto proto = onesay::control::generated::lookup_contract_protocol(version);
      if (proto.has_value() && !proto->served) {
        unserved = version;
      }
    }
    ControlClientConfig bad_proto;
    bad_proto.contract_protocol = unserved == 0 ? 98 : unserved;
    bad_proto.transport = mock;
    ONESAY_CHECK_THROWS(ControlClient{bad_proto}, OneSayError);
  }
  {
    ControlClientConfig bad_proto;
    bad_proto.contract_protocol = 99;
    bad_proto.transport = mock;
    ONESAY_CHECK_THROWS(ControlClient{bad_proto}, OneSayError);
  }

  // 2. Served operation admitting registry digest sends OneSay-Registry-Digest & OneSay-Delegation-Id.
  {
    CallOptions opts;
    opts.delegation_id = "dlg_test_1";
    const auto raw = client.execute_raw(OperationId::ListAgentDefinitions, std::nullopt, opts);
    ONESAY_CHECK_EQ(raw.status_code, 200);
    ONESAY_CHECK_EQ(raw.request_id, std::string("req_ad_1"));
    const auto req = mock->requests().back();
    ONESAY_CHECK(req.find_header("Authorization").has_value());
    ONESAY_CHECK(req.find_header("OneSay-Registry-Digest").has_value());
    ONESAY_CHECK_EQ(std::string(*req.find_header("OneSay-Registry-Digest")), client.resolved_registry_digest());
    ONESAY_CHECK(req.find_header("OneSay-Delegation-Id").has_value());
    ONESAY_CHECK_EQ(std::string(*req.find_header("OneSay-Delegation-Id")), std::string("dlg_test_1"));
  }

  // 2b. Protocol-1 op (admits_registry_digest=false) omits header and rejects explicit digest override;
  //     the protocol 7 pairing op (ListMyDevices) omits the header while protocol 7 is
  //     unserved and carries the client's declared digest once it is served.
  {
    const auto resp = client.get_rtc_connection("conn_1");
    ONESAY_CHECK_EQ(resp.status_code, 200);
    const auto req = mock->requests().back();
    ONESAY_CHECK(!req.find_header("OneSay-Registry-Digest").has_value());

    CallOptions bad_digest;
    bad_digest.registry_digest = client.resolved_registry_digest();
    ONESAY_CHECK_THROWS(client.get_rtc_connection("conn_1", bad_digest), OneSayError);

    const auto mine = client.list_my_devices();
    ONESAY_CHECK_EQ(mine.status_code, 200);
    const auto mine_req = mock->requests().back();
    const auto pairing_proto = onesay::control::generated::lookup_contract_protocol(7);
    if (pairing_proto.has_value() && pairing_proto->served) {
      ONESAY_CHECK(mine_req.find_header("OneSay-Registry-Digest").has_value());
      ONESAY_CHECK_EQ(std::string(*mine_req.find_header("OneSay-Registry-Digest")), client.resolved_registry_digest());
    } else {
      ONESAY_CHECK(!mine_req.find_header("OneSay-Registry-Digest").has_value());
    }
  }

  // 3. Device-principal operation NEVER sends OneSay-Registry-Digest and rejects explicit override.
  {
    const auto resp = client.get_device_agent_call("dev_1");
    ONESAY_CHECK_EQ(resp.status_code, 200);
    const auto req = mock->requests().back();
    ONESAY_CHECK(!req.find_header("OneSay-Registry-Digest").has_value());

    CallOptions explicit_digest;
    explicit_digest.registry_digest = client.resolved_registry_digest();
    ONESAY_CHECK_THROWS(client.get_device_agent_call("dev_1", explicit_digest), OneSayError);
  }

  // 4. Anonymous /v1/agent-calls/join NEVER sends Authorization even when client holds bearer_token.
  {
    AgentCallJoinRequest join_req;
    join_req.join_secret = std::string(43u, 'j');
    join_req.display_name = "Alice";
    const auto resp = client.join_agent_call(join_req);
    ONESAY_CHECK_EQ(resp.status_code, 200);
    ONESAY_CHECK_EQ(resp.request_id, std::string("req_guest_1"));
    const auto req = mock->requests().back();
    ONESAY_CHECK(!req.find_header("Authorization").has_value());
    ONESAY_CHECK(req.find_header("Idempotency-Key").has_value());
    ONESAY_CHECK(is_valid_idempotency_key(*req.find_header("Idempotency-Key")));
  }

  // 5. HTTP 204 No Content returns cleanly with empty body and auto-generated Idempotency-Key.
  {
    const auto raw = client.revoke_rtc_connection("conn_1");
    ONESAY_CHECK_EQ(raw.status_code, 204);
    ONESAY_CHECK_EQ(raw.request_id, std::string("req_rev_204"));
    ONESAY_CHECK(raw.body.empty());
    const auto req = mock->requests().back();
    ONESAY_CHECK(req.find_header("Idempotency-Key").has_value());
  }

  // 6. Invalid explicit Idempotency-Key is rejected before sending.
  {
    const std::size_t before = mock->requests().size();
    CallOptions bad_idem;
    bad_idem.idempotency_key = "bad/key";
    ONESAY_CHECK_THROWS(client.revoke_rtc_connection("conn_1", bad_idem), OneSayError);
    ONESAY_CHECK_EQ(mock->requests().size(), before);
  }
}

ONESAY_TEST("control_error_decoding_and_retry_after") {
  const auto d1 = parse_retry_after_ms("3", 1700000000);
  ONESAY_CHECK(d1.has_value());
  ONESAY_CHECK_EQ(*d1, 3000);

  // IMF-fixdate 5 seconds in the future from 1700000000 (Tue, 14 Nov 2023 22:13:20 GMT -> 22:13:25 GMT).
  const auto d2 = parse_retry_after_ms("Tue, 14 Nov 2023 22:13:25 GMT", 1700000000);
  ONESAY_CHECK(d2.has_value());
  ONESAY_CHECK_EQ(*d2, 5000);

  // Fallback 429 error when body is not a JSON envelope.
  const OneSayError rate_err = decode_api_error("Too Many Requests", 429, "req_rl_1", 2500);
  ONESAY_CHECK(rate_err.code() == ErrorCode::RateLimited);
  ONESAY_CHECK_EQ(rate_err.status(), 429);
  ONESAY_CHECK(rate_err.retryable());
  ONESAY_CHECK_EQ(rate_err.request_id(), std::string("req_rl_1"));
  ONESAY_CHECK(rate_err.retry_after_ms().has_value());
  ONESAY_CHECK_EQ(*rate_err.retry_after_ms(), 2500);
}

ONESAY_TEST("real_loopback_http_transport_streaming_caps_redirects_schemes_and_concurrency") {
  // Real TCP loopback server exercising LoopbackHttpTransport over 127.0.0.1.
  onesay_test::LoopbackTestServer target_server([](const onesay_test::LoopbackRawRequest&) {
    return http_response(200, "OK", R"({"secret":"must_never_be_followed"})");
  });

  const std::string redirect_target = target_server.base_url() + "/never-follow";

  onesay_test::LoopbackTestServer server([&redirect_target](const onesay_test::LoopbackRawRequest& req) -> std::string {
    if (req.target == "/v1/rtc/connections/conn_ok") {
      return http_response(200, "OK",
                           R"({"data":{"connection_id":"conn_ok","room_id":"rm_lb","state":"active"}})",
                           {{"X-OneSay-Request-ID", "req_lb_ok"}});
    }
    if (req.target == "/v1/rtc/connections/conn_chunked") {
      const std::string p1 = R"({"data":{"connection_id":"conn_chunked",)";
      const std::string p2 = R"("room_id":"rm_ch","state":"active"}})";
      std::ostringstream oss;
      oss << "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n";
      oss << std::hex << p1.size() << "\r\n" << p1 << "\r\n";
      oss << std::hex << p2.size() << "\r\n" << p2 << "\r\n";
      oss << "0\r\n\r\n";
      return oss.str();
    }
    if (req.target == "/v1/rtc/connections/conn_chunked_ext_bws") {
      // Valid RFC 9112 chunk size with BWS + extension.
      const std::string p = R"({"data":{"connection_id":"conn_ext","room_id":"rm_ext","state":"active"}})";
      std::ostringstream oss;
      oss << "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n";
      oss << std::hex << p.size() << " ;ext=1\r\n" << p << "\r\n";
      oss << "0 ;end=1\r\n\r\n";
      return oss.str();
    }
    if (req.target == "/v1/rtc/connections/conn_chunked_bad_ext") {
      // Malformed chunk header with no leading hex digits (";ext=1") MUST fail closed, never truncate to 0!
      return "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n;ext=1\r\n\r\n";
    }
    if (req.target == "/v1/rtc/connections/conn_dup_cl_conflict") {
      return "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 5\r\nConnection: close\r\n\r\n{}";
    }
    if (req.target == "/v1/rtc/connections/conn_bad_cl") {
      return "HTTP/1.1 200 OK\r\nContent-Length: 2abc\r\nConnection: close\r\n\r\n{}";
    }
    if (req.target == "/v1/rtc/connections/conn_bad_status_4digit") {
      return "HTTP/1.1 2000 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}";
    }
    if (req.target == "/v1/rtc/connections/conn_bodyless_post/revoke") {
      bool saw_cl_zero = false;
      for (const auto& [k, v] : req.headers) {
        std::string lk = k;
        for (char& ch : lk) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (lk == "content-length" && v == "0") {
          saw_cl_zero = true;
        }
      }
      if (!saw_cl_zero) {
        return http_response(400, "Bad Request", R"({"error":{"code":"message_invalid","message":"missing Content-Length: 0"}})");
      }
      return "HTTP/1.1 204 No Content\r\nX-OneSay-Request-ID: req_cl0\r\nConnection: close\r\n\r\n";
    }
    if (req.target == "/v1/rtc/connections/conn_302") {
      return "HTTP/1.1 302 Found\r\nLocation: " + redirect_target +
             "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    }
    if (req.target == "/v1/rtc/connections/conn_over_64k") {
      std::string big(kRtcMaxResponseBytes + 1024u, 'x');
      return http_response(200, "OK", big);
    }
    if (req.target == "/v1/me/devices") {
      // Return > 1 MiB chunked payload to verify Control streaming cap aborts mid-stream.
      std::ostringstream oss;
      oss << "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n";
      const std::string chunk(32768u, 'y');
      for (int i = 0; i < 36; ++i) {
        oss << std::hex << chunk.size() << "\r\n" << chunk << "\r\n";
      }
      oss << "0\r\n\r\n";
      return oss.str();
    }
    return http_response(404, "Not Found", R"({"error":{"code":"NOT_FOUND","message":"missing","type":"not_found","request_id":"req_404","retryable":false}})");
  });

  auto transport = std::make_shared<LoopbackHttpTransport>();
  ControlClientConfig cfg;
  cfg.environment = OneSayEnvironment::custom(server.base_url());
  cfg.bearer_token = "loopback_client_bearer";
  cfg.transport = transport;
  ControlClient client(cfg);

  // 1. Standard JSON GET over real TCP loopback.
  {
    const auto resp = client.get_rtc_connection("conn_ok");
    ONESAY_CHECK_EQ(resp.status_code, 200);
    ONESAY_CHECK_EQ(resp.request_id, std::string("req_lb_ok"));
    ONESAY_CHECK_EQ(resp.data.connection_id, std::string("conn_ok"));
    ONESAY_CHECK_EQ(resp.data.room_id, std::string("rm_lb"));
  }

  // 2. Chunked Transfer-Encoding decoding over real TCP loopback.
  {
    const auto resp = client.get_rtc_connection("conn_chunked");
    ONESAY_CHECK_EQ(resp.status_code, 200);
    ONESAY_CHECK_EQ(resp.data.connection_id, std::string("conn_chunked"));
  }

  // 3. HTTP 302 redirect MUST be refused and redirect target MUST receive 0 hits.
  {
    bool caught_redirect = false;
    try {
      (void)client.get_rtc_connection("conn_302");
    } catch (const OneSayError& err) {
      caught_redirect = (err.status() == 302 && err.type() == "sdk.redirect_refused");
    }
    ONESAY_CHECK(caught_redirect);
    ONESAY_CHECK_EQ(target_server.request_count(), 0);
  }

  // 4. RTC 64 KiB cap aborts oversized response.
  {
    bool caught_large = false;
    try {
      (void)client.get_rtc_connection("conn_over_64k");
    } catch (const OneSayError& err) {
      caught_large = (err.type() == "sdk.response_too_large");
    }
    ONESAY_CHECK(caught_large);
  }

  // 5. Control 1 MiB cap aborts oversized chunked response mid-stream.
  {
    bool caught_large = false;
    try {
      (void)client.list_my_devices();
    } catch (const OneSayError& err) {
      caught_large = (err.type() == "sdk.response_too_large");
    }
    ONESAY_CHECK(caught_large);
  }

  // 6. Disallowed URI schemes (file://, ftp://) rejected before socket creation.
  {
    HttpRequest bad_req;
    bad_req.method = "GET";
    bad_req.url = "file:///etc/passwd";
    ONESAY_CHECK_THROWS(transport->send(bad_req), OneSayError);

    bad_req.url = "ftp://127.0.0.1/data";
    ONESAY_CHECK_THROWS(transport->send(bad_req), OneSayError);

    // Non-loopback plaintext HTTP rejected.
    bad_req.url = "http://api.onesay.com/v1/me/devices";
    ONESAY_CHECK_THROWS(transport->send(bad_req), OneSayError);

    // Header name colon injection and CRLF control characters rejected.
    HttpRequest bad_hdr;
    bad_hdr.method = "GET";
    bad_hdr.url = server.base_url() + "/v1/rtc/connections/conn_ok";
    bad_hdr.headers.emplace_back("X-Foo:bar", "val");
    ONESAY_CHECK_THROWS(transport->send(bad_hdr), OneSayError);

    bad_hdr.headers.clear();
    bad_hdr.headers.emplace_back("X-Ok", "val\r\nInjected: 1");
    ONESAY_CHECK_THROWS(transport->send(bad_hdr), OneSayError);
  }

  // 6b. Bodyless POST sends Content-Length: 0; valid chunk extension passes;
  //     malformed chunk ";ext=1", conflicting/invalid Content-Length, and 4-digit status fail closed.
  {
    const auto rev = client.revoke_rtc_connection("conn_bodyless_post");
    ONESAY_CHECK_EQ(rev.status_code, 204);
    ONESAY_CHECK_EQ(rev.request_id, std::string("req_cl0"));

    const auto ext_ok = client.get_rtc_connection("conn_chunked_ext_bws");
    ONESAY_CHECK_EQ(ext_ok.status_code, 200);
    ONESAY_CHECK_EQ(ext_ok.data.connection_id, std::string("conn_ext"));

    ONESAY_CHECK_THROWS(client.get_rtc_connection("conn_chunked_bad_ext"), OneSayError);
    ONESAY_CHECK_THROWS(client.get_rtc_connection("conn_dup_cl_conflict"), OneSayError);
    ONESAY_CHECK_THROWS(client.get_rtc_connection("conn_bad_cl"), OneSayError);
    ONESAY_CHECK_THROWS(client.get_rtc_connection("conn_bad_status_4digit"), OneSayError);
  }

  // 7. Pre-set cancel_flag aborts immediately.
  {
    auto flag = std::make_shared<std::atomic<bool>>(true);
    CallOptions opts;
    opts.cancel_flag = flag;
    bool caught_cancel = false;
    try {
      (void)client.get_rtc_connection("conn_ok", opts);
    } catch (const OneSayError& err) {
      caught_cancel = (err.type() == "sdk.request_cancelled");
    }
    ONESAY_CHECK(caught_cancel);
  }

  // 8. Concurrent multi-thread requests against shared ControlClient & LoopbackHttpTransport.
  {
    std::atomic<int> ok_count{0};
    std::vector<std::thread> workers;
    for (int i = 0; i < 4; ++i) {
      workers.emplace_back([&client, &ok_count]() {
        const auto resp = client.get_rtc_connection("conn_ok");
        if (resp.status_code == 200 && resp.data.connection_id == "conn_ok") {
          ok_count.fetch_add(1, std::memory_order_acq_rel);
        }
      });
    }
    for (auto& t : workers) t.join();
    ONESAY_CHECK_EQ(ok_count.load(), 4);
  }
}
