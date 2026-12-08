#include "test_framework.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "onesay/control/client.hpp"
#include "onesay/control/crypto.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/pairing.hpp"
#include "onesay/control/transport.hpp"
#include "onesay/control/webhooks.hpp"

namespace {

using namespace onesay::control;
using namespace onesay::control::generated;

class PairingMockTransport final : public HttpTransport {
 public:
  using Handler = std::function<HttpResponse(const HttpRequest&)>;
  explicit PairingMockTransport(Handler h) : h_(std::move(h)) {}
  HttpResponse send(const HttpRequest& req) override { return h_(req); }

 private:
  Handler h_;
};

} // namespace

ONESAY_TEST("pairing_code_normalization_and_qr_url_strict_rules") {
  // Crockford Base32 normalization (O->0, I->1, L->1, separators stripped).
  ONESAY_CHECK_EQ(normalize_pairing_user_code("ab-cd ef"), std::string("ABCDEF"));
  ONESAY_CHECK_EQ(normalize_pairing_user_code("o1i_l2z"), std::string("01112Z"));
  ONESAY_CHECK_EQ(format_pairing_user_code("o1i_l2z"), std::string("011-12Z"));
  ONESAY_CHECK_THROWS(normalize_pairing_user_code("ABCDUF"), OneSayError);  // U forbidden
  ONESAY_CHECK_THROWS(normalize_pairing_user_code("ABCDE"), OneSayError);   // too short
  ONESAY_CHECK_THROWS(normalize_pairing_user_code("ABCDEFG"), OneSayError); // too long

  // Valid HTTPS QR URL across all 4 exact allowed paths (trailing slash normalized cleanly).
  const std::vector<std::pair<std::string, std::string>> allowed_paths = {
      {"/pair", "/pair"},
      {"/pair/", "/pair"},
      {"/cloud/pair", "/cloud/pair"},
      {"/cloud/pair/", "/cloud/pair"},
  };
  for (const auto& [path, expected_path] : allowed_paths) {
    const auto parsed = parse_pairing_qr_url("https://api.onesay.com" + path + "?user_code=ab-cd23");
    ONESAY_CHECK_EQ(parsed.host, std::string("api.onesay.com"));
    ONESAY_CHECK_EQ(parsed.path, expected_path);
    ONESAY_CHECK_EQ(parsed.user_code, std::string("ABCD23"));
    ONESAY_CHECK_EQ(parsed.formatted_user_code, std::string("ABC-D23"));
  }

  // Trailing dot host normalization & allowed_hosts pinning.
  {
    const auto parsed = parse_pairing_qr_url(
        "https://API.ONESAY.COM./pair?code=o1il23", {"api.onesay.com"});
    ONESAY_CHECK_EQ(parsed.host, std::string("api.onesay.com"));
    ONESAY_CHECK_EQ(parsed.user_code, std::string("011123"));
    ONESAY_CHECK_THROWS(
        parse_pairing_qr_url("https://api.onesay.com/pair?code=ABCD23", {"other.invalid"}),
        OneSayError);
  }

  // Loopback HTTP allowed for local tooling; non-loopback HTTP rejected.
  {
    const auto parsed = parse_pairing_qr_url("http://127.0.0.1:4410/pair?code=ABCD23");
    ONESAY_CHECK_EQ(parsed.host, std::string("127.0.0.1"));
    ONESAY_CHECK_THROWS(parse_pairing_qr_url("http://api.onesay.com/pair?code=ABCD23"), OneSayError);
  }

  // Strictly reject #fragment, duplicate code/user_code, non-exact paths, credentials, and retired legacy domain.
  ONESAY_CHECK_THROWS(parse_pairing_qr_url("https://api.onesay.com/pair?code=ABCD23#frag"), OneSayError);
  ONESAY_CHECK_THROWS(parse_pairing_qr_url("https://api.onesay.com/pair?code=ABCD23&user_code=ABCD23"), OneSayError);
  ONESAY_CHECK_THROWS(parse_pairing_qr_url("https://api.onesay.com/pair?code=ABCD23&code=EFGH45"), OneSayError);
  ONESAY_CHECK_THROWS(parse_pairing_qr_url("https://api.onesay.com/pair///?code=ABCD23"), OneSayError);
  ONESAY_CHECK_THROWS(parse_pairing_qr_url("https://api.onesay.com/pair/extra?code=ABCD23"), OneSayError);
  const std::string creds_url = std::string("https://user:pass") + "@" + "api.onesay.com/pair?code=ABCD23";
  ONESAY_CHECK_THROWS(parse_pairing_qr_url(creds_url), OneSayError);
  const std::string retired_host = std::string("api.") + "onesay" + "." + "io";
  ONESAY_CHECK_THROWS(parse_pairing_qr_url("https://" + retired_host + "/pair?code=ABCD23"), OneSayError);
}

ONESAY_TEST("pairing_control_calls_and_zero_secret_response_guard") {
  bool inject_forbidden_secret = false;
  auto transport = std::make_shared<PairingMockTransport>([&inject_forbidden_secret](const HttpRequest& req) {
    if (inject_forbidden_secret) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"pairing_session_id":"dps_1","user_code":"ABC-D23","status":"pending","device_secret":"leaked"}})",
      };
    }
    if (req.url.find("/v1/device-pairings/lookup") != std::string::npos) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"session_id":"dps_1","status":"pending","board_family":"esp32","hardware_short_id":"HW01","model":"OneBot","ownership_state":"unclaimed","expires_at":"2026-12-09T00:00:00Z","workspaces":[]}})",
      };
    }
    if (req.url.find("/v1/device-pairings/claim") != std::string::npos) {
      return HttpResponse{
          200,
          {},
          R"({"data":{"session_id":"dps_1","status":"claimed","device":{"id":"dev_1","project_id":"prj_1","environment_id":"env_1","application_id":"app_1","name":"Robot Arm","model":"OneBot","status":"active","firmware_version":"1.0.0","sdk_version":"0.1.0","metadata":{},"created_at":"2026-12-08T12:00:00Z","updated_at":"2026-12-08T12:00:00Z"},"organization_id":"org_1","project_id":"prj_1","environment_id":"env_1","application_id":"app_1","reused_existing_device":false,"standing_consent_required":false}})",
      };
    }
    return HttpResponse{
        200,
        {},
        R"({"data":[{"device":{"id":"dev_1","project_id":"prj_1","environment_id":"env_1","application_id":"app_1","name":"Robot Arm","model":"OneBot","status":"active","firmware_version":"1.0.0","sdk_version":"0.1.0","metadata":{},"created_at":"2026-12-08T12:00:00Z","updated_at":"2026-12-08T12:00:00Z"},"organization_id":"org_1","organization_name":"Demo","project_name":"Lab","environment_kind":"production","is_personal_workspace":true}]})",
    };
  });

  ControlClientConfig cfg;
  cfg.bearer_token = "user_companion_token";
  cfg.transport = transport;
  ControlClient client(cfg);

  const auto looked = client.lookup_device_pairing("ab-cd23");
  ONESAY_CHECK_EQ(looked.data.session_id, std::string("dps_1"));
  ONESAY_CHECK_EQ(looked.data.status, std::string("pending"));

  DevicePairingConfirmRequest confirm_req;
  confirm_req.user_code = "ab-cd23";
  confirm_req.workspace_mode = "personal";
  confirm_req.device_name = "Robot Arm";
  const auto claimed = client.claim_device_pairing(confirm_req);
  ONESAY_CHECK_EQ(claimed.data.device.id, std::string("dev_1"));

  const auto mine = client.list_my_devices();
  ONESAY_CHECK_EQ(mine.data.size(), static_cast<std::size_t>(1u));
  ONESAY_CHECK_EQ(mine.data[0].device.id, std::string("dev_1"));

  // Companion response containing any forbidden secret field must throw fail-closed.
  inject_forbidden_secret = true;
  ONESAY_CHECK_THROWS(client.lookup_device_pairing("ABCD23"), OneSayError);
  ONESAY_CHECK_THROWS(assert_no_forbidden_pairing_secrets_json(R"({"nested":{"provisioning_code":"p"}})"), OneSayError);
  ONESAY_CHECK_THROWS(assert_no_forbidden_pairing_secrets_json(R"({"data":[{"secret_hash":"h"}]})"), OneSayError);
}

ONESAY_TEST("webhooks_hmac_verification_rotation_replay_and_fail_closed_parsing") {
  const std::string raw_key_1 = "test-webhook-signing-key-one-001";
  const std::string raw_key_2 = "test-webhook-signing-key-two-002";
  const std::string whsec_1 =
      "whsec_" + base64_encode(reinterpret_cast<const std::uint8_t*>(raw_key_1.data()), raw_key_1.size());
  const std::string whsec_2 =
      "whsec_" + base64_encode(reinterpret_cast<const std::uint8_t*>(raw_key_2.data()), raw_key_2.size());

  const std::string payload =
      R"({"event_id":"evt_1","event_type":"call.ended","schema_version":"1","idempotency_key":"idem_00000001","occurred_at":"2026-12-08T10:00:00Z","environment_id":"env_1","room_id":"rm_1","agent_execution_id":"aex_1","seq":7,"external_ids":{"ticket":"t_1"},"data":{"reason":"completed"}})";
  const std::int64_t ts = 1765188000;
  const std::string msg_id = "msg_001";

  const std::string sig_1 = sign_webhook_payload(whsec_1, msg_id, ts, payload);
  const std::string sig_2 = sign_webhook_payload(whsec_2, msg_id, ts, payload);

  WebhookVerifyOptions opts;
  opts.now_unix_secs = ts + 45; // within default 300s tolerance
  opts.tolerance_secs = 300;

  // 1. Single secret valid verify & parse.
  verify_webhook_signature(payload, msg_id, std::to_string(ts), sig_1, whsec_1, opts);

  const std::map<std::string, std::string> headers = {
      {"Webhook-Id", msg_id},
      {"Webhook-Timestamp", std::to_string(ts)},
      {"Webhook-Signature", "v1,invalid_first_sig " + sig_2},
  };
  ONESAY_CHECK(verify_webhook_headers(headers, payload, std::vector<std::string>{whsec_1, whsec_2}, opts));
  const WebhookEvent ev = parse_webhook_event(headers, payload, std::vector<std::string>{whsec_1, whsec_2}, opts);
  ONESAY_CHECK_EQ(ev.event_id, std::string("evt_1"));
  ONESAY_CHECK_EQ(ev.event_type, std::string("call.ended"));
  ONESAY_CHECK_EQ(ev.seq, 7LL);
  ONESAY_CHECK_EQ(ev.external_ids.at("ticket"), std::string("t_1"));

  // 2. Replay window enforcement (stale and too-far-future rejected).
  {
    WebhookVerifyOptions stale_opts = opts;
    stale_opts.now_unix_secs = ts + 301;
    ONESAY_CHECK_THROWS(
        verify_webhook_signature(payload, msg_id, std::to_string(ts), sig_1, whsec_1, stale_opts),
        OneSayError);

    WebhookVerifyOptions future_opts = opts;
    future_opts.now_unix_secs = ts - 301;
    ONESAY_CHECK_THROWS(
        verify_webhook_signature(payload, msg_id, std::to_string(ts), sig_1, whsec_1, future_opts),
        OneSayError);
  }

  // 3. Empty webhook-timestamp MUST fail closed even when disable_timestamp_check = true.
  {
    WebhookVerifyOptions no_ts_check;
    no_ts_check.disable_timestamp_check = true;
    ONESAY_CHECK_THROWS(verify_webhook_signature(payload, msg_id, "", sig_1, whsec_1, no_ts_check), OneSayError);
    ONESAY_CHECK_THROWS(verify_webhook_signature(payload, msg_id, "   ", sig_1, whsec_1, no_ts_check), OneSayError);
    ONESAY_CHECK_THROWS(verify_webhook_signature(payload, msg_id, "0", sig_1, whsec_1, no_ts_check), OneSayError);
  }

  // 4. Malformed whsec_ base64 MUST fail closed (NEVER fall back to treating raw bytes as plaintext!).
  {
    const std::string bad_whsec = "whsec_***not-valid-base64***";
    ONESAY_CHECK_THROWS(sign_webhook_payload(bad_whsec, msg_id, ts, payload), OneSayError);
    ONESAY_CHECK_THROWS(
        verify_webhook_signature(payload, msg_id, std::to_string(ts), sig_1, bad_whsec, opts),
        OneSayError);
  }

  // 5. Tampered payload fails verification.
  ONESAY_CHECK_THROWS(
      verify_webhook_signature(payload + " ", msg_id, std::to_string(ts), sig_1, whsec_1, opts),
      OneSayError);
}
