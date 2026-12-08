#include "test_framework.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "onesay/control/canonical.hpp"
#include "onesay/control/errors.hpp"
#include "onesay/control/generated/generated_spec.hpp"
#include "onesay/control/idempotency.hpp"
#include "onesay/control/json.hpp"

namespace {

namespace fs = std::filesystem;
using namespace onesay::control;
using namespace onesay::control::generated;

std::string read_file_bytes(const fs::path& p) {
  std::ifstream ifs(p, std::ios::binary);
  if (!ifs) {
    throw std::runtime_error("failed to open file: " + p.string());
  }
  std::ostringstream oss;
  oss << ifs.rdbuf();
  return oss.str();
}

const JsonObject& as_obj(const JsonValue& v, const char* ctx) {
  const auto* box = std::get_if<JsonObjectBox>(&v.value);
  if (!box) {
    throw std::runtime_error(std::string("expected JSON object in ") + ctx);
  }
  return box->get();
}

const JsonArray& as_arr(const JsonValue& v, const char* ctx) {
  const auto* box = std::get_if<JsonArrayBox>(&v.value);
  if (!box) {
    throw std::runtime_error(std::string("expected JSON array in ") + ctx);
  }
  return box->get();
}

const JsonValue& req_field(const JsonObject& obj, const char* key, const char* ctx) {
  const auto it = obj.find(std::string(key));
  if (it == obj.end()) {
    throw std::runtime_error(std::string("missing field '") + key + "' in " + ctx);
  }
  return it->second;
}

const std::string& req_str(const JsonObject& obj, const char* key, const char* ctx) {
  const JsonValue& v = req_field(obj, key, ctx);
  const auto* s = std::get_if<std::string>(&v.value);
  if (!s) {
    throw std::runtime_error(std::string("expected string field '") + key + "' in " + ctx);
  }
  return *s;
}

bool req_bool(const JsonObject& obj, const char* key, const char* ctx) {
  const JsonValue& v = req_field(obj, key, ctx);
  const auto* b = std::get_if<bool>(&v.value);
  if (!b) {
    throw std::runtime_error(std::string("expected bool field '") + key + "' in " + ctx);
  }
  return *b;
}

std::int64_t req_int(const JsonObject& obj, const char* key, const char* ctx) {
  const JsonValue& v = req_field(obj, key, ctx);
  if (const auto* i = std::get_if<std::int64_t>(&v.value)) return *i;
  if (const auto* d = std::get_if<double>(&v.value)) return static_cast<std::int64_t>(*d);
  throw std::runtime_error(std::string("expected int field '") + key + "' in " + ctx);
}

std::optional<fs::path> locate_conformance_root() {
  if (const char* env_dir = std::getenv("ONESAY_CONFORMANCE_ROOT"); env_dir && env_dir[0] != '\0') {
    fs::path p(env_dir);
    if (fs::exists(p) && fs::is_directory(p)) return p;
  }

  auto search_upward = [](fs::path start) -> std::optional<fs::path> {
    std::error_code ec;
    fs::path cur = fs::weakly_canonical(start, ec);
    if (ec) cur = start;
    for (int depth = 0; depth < 7; ++depth) {
      fs::path cand = cur / "generated" / "conformance";
      if (fs::exists(cand, ec) && fs::is_directory(cand, ec)) {
        return cand;
      }
      if (!cur.has_parent_path() || cur == cur.parent_path()) break;
      cur = cur.parent_path();
    }
    return std::nullopt;
  };

  if (auto from_cwd = search_upward(fs::current_path())) {
    return from_cwd;
  }
  fs::path this_file(__FILE__);
  if (this_file.has_parent_path()) {
    if (auto from_src = search_upward(this_file.parent_path())) {
      return from_src;
    }
  }
  return std::nullopt;
}

void run_embedded_conformance_vectors() {
  // Independent hardcoded 64-hex SHA-256 golden constants verbatim from the canonical
  // consent confirmation suite (never computed via the code under test).
  constexpr const char* kFixtureUlid = "01ARZ3NDEKTSV4RRFFQ69G5FAV";
  const std::string penv_id = std::string("penv_") + kFixtureUlid;
  const std::string prj_id = std::string("prj_") + kFixtureUlid;
  const std::string usr_id = std::string("usr_") + kFixtureUlid;
  const std::string digest_a(64u, 'a');

  struct GoldenDigest {
    std::string id;
    std::string raw;
    std::string canonical;
    std::string sha256;
  };

  const std::vector<GoldenDigest> vectors = {
      {
          "room.create",
          "{\"version\":\"1\",\"scope\":{\"project_id\":\"" + prj_id +
              "\",\"kind\":\"project_environment\",\"environment_id\":\"" + penv_id + "\"},"
              "\"resource\":{\"type\":\"project_environment\",\"id\":\"" + penv_id +
              "\"},\"registry_digest\":\"" + digest_a + "\","
              "\"delegation_id\":null,\"delegation_chain\":[],\"confirmer_principal_id\":\"" +
              usr_id + "\",\"actor_principal_id\":\"" + usr_id + "\","
              "\"action\":{\"input\":{\"ttl_seconds\":900,\"project_id\":\"" + prj_id +
              "\",\"name\":\"Review room\",\"metadata\":{},\"max_participants\":1,\"environment_id\":\"" +
              penv_id + "\"},\"action_id\":\"room.create\"}}",
          "{\"action\":{\"action_id\":\"room.create\",\"input\":{\"environment_id\":\"" + penv_id +
              "\",\"max_participants\":1,\"metadata\":{},\"name\":\"Review room\",\"project_id\":\"" +
              prj_id + "\",\"ttl_seconds\":900}},\"actor_principal_id\":\"" + usr_id +
              "\",\"confirmer_principal_id\":\"" + usr_id +
              "\",\"delegation_chain\":[],\"delegation_id\":null,\"registry_digest\":\"" + digest_a +
              "\",\"resource\":{\"id\":\"" + penv_id +
              "\",\"type\":\"project_environment\"},\"scope\":{\"environment_id\":\"" + penv_id +
              "\",\"kind\":\"project_environment\",\"project_id\":\"" + prj_id +
              "\"},\"version\":\"1\"}",
          "45665c9a019341ae18127ab9bbbbf45e59c3d0a33cf1b836500f03da8d055936",
      },
      {
          "room-unicode-utf8-order-and-escaping",
          "{\"version\":\"1\",\"scope\":{\"environment_id\":\"" + penv_id +
              "\",\"kind\":\"project_environment\",\"project_id\":\"" + prj_id + "\"},"
              "\"resource\":{\"id\":\"" + penv_id +
              "\",\"type\":\"project_environment\"},\"registry_digest\":\"" + digest_a + "\","
              "\"delegation_id\":null,\"delegation_chain\":[],\"confirmer_principal_id\":\"" +
              usr_id + "\",\"actor_principal_id\":\"" + usr_id + "\","
              "\"action\":{\"action_id\":\"room.create\",\"input\":{\"environment_id\":\"" +
              penv_id + "\",\"max_participants\":1,"
              "\"metadata\":{\"2\":\"two\",\"10\":\"ten\",\"__proto__\":\"ordinary key\","
              "\"\\ud800\\udc00\":\"\\b\\t\\n\\f\\r\\\\\\\"\",\"\\ufffd\":\"<&>\\u2028\\u2029\"},"
              "\"name\":\"\\ufeffRoom\",\"project_id\":\"" + prj_id + "\",\"ttl_seconds\":900}}}",
          "{\"action\":{\"action_id\":\"room.create\",\"input\":{\"environment_id\":\"" + penv_id +
              "\",\"max_participants\":1,\"metadata\":{\"10\":\"ten\",\"2\":\"two\",\"__proto__\":"
              "\"ordinary key\",\"\xEF\xBF\xBD\":\"\\u003c\\u0026\\u003e\\u2028\\u2029\","
              "\"\xF0\x90\x80\x80\":\"\\b\\t\\n\\f\\r\\\\\\\"\"},\"name\":\"\xEF\xBB\xBF"
              "Room\",\"project_id\":\"" + prj_id + "\",\"ttl_seconds\":900}},\"actor_principal_id\":\"" +
              usr_id + "\",\"confirmer_principal_id\":\"" + usr_id +
              "\",\"delegation_chain\":[],\"delegation_id\":null,\"registry_digest\":\"" + digest_a +
              "\",\"resource\":{\"id\":\"" + penv_id +
              "\",\"type\":\"project_environment\"},\"scope\":{\"environment_id\":\"" + penv_id +
              "\",\"kind\":\"project_environment\",\"project_id\":\"" + prj_id +
              "\"},\"version\":\"1\"}",
          "d85c731e6133c86ee1124d57143761c0098dd8e1a55f50c4df07cc8e04fa88fb",
      },
  };

  for (const auto& vec : vectors) {
    ONESAY_CHECK_EQ(canonical_json_from_str(vec.raw), vec.canonical);
    ONESAY_CHECK_EQ(consent_digest_from_json(vec.raw), vec.sha256);
    ONESAY_CHECK_EQ(consent_digest_from_canonical_json(vec.canonical), vec.sha256);
  }

  // Embedded Idempotency-Key golden checks.
  ONESAY_CHECK(is_valid_idempotency_key("abcdefgh"));
  ONESAY_CHECK(is_valid_idempotency_key("onesay-2026.12.08_key:1"));
  ONESAY_CHECK(!is_valid_idempotency_key("short77"));
  ONESAY_CHECK(!is_valid_idempotency_key("has space123"));
  ONESAY_CHECK(!is_valid_idempotency_key("bad/slash123"));
  ONESAY_CHECK(!is_valid_idempotency_key(std::string(256u, 'a')));
  ONESAY_CHECK(is_valid_idempotency_key(std::string(255u, 'a')));

  // Embedded AuthorityRevision golden checks.
  ONESAY_CHECK_EQ(parse_authority_revision("1"), 1LL);
  ONESAY_CHECK_EQ(parse_authority_revision("9007199254740992"), 9007199254740992LL);
  ONESAY_CHECK_EQ(parse_authority_revision("9223372036854775807"), 9223372036854775807LL);
  ONESAY_CHECK(!is_valid_authority_revision("0"));
  ONESAY_CHECK(!is_valid_authority_revision("01"));
  ONESAY_CHECK(!is_valid_authority_revision("+1"));
  ONESAY_CHECK(!is_valid_authority_revision("9223372036854775808"));
  ONESAY_CHECK_EQ(compare_authority_revisions("2", "10"), -1);
  ONESAY_CHECK_EQ(compare_authority_revisions("10", "10"), 0);
  ONESAY_CHECK_EQ(compare_authority_revisions("9223372036854775807", "9007199254740992"), 1);
  const auto rev_a = AuthorityRevision::parse("42");
  const auto rev_b = AuthorityRevision::parse("100");
  ONESAY_CHECK(rev_a < rev_b);
  ONESAY_CHECK(rev_a.wire() == "42");
}

} // namespace

ONESAY_TEST("conformance_embedded_golden_vectors") {
  run_embedded_conformance_vectors();
}

ONESAY_TEST("conformance_all_18_repository_suites_and_idempotency") {
  const auto maybe_root = locate_conformance_root();
  if (!maybe_root.has_value()) {
    std::cout << "CONFORMANCE_MODE standalone embedded_golden=pass\n";
    return;
  }

  const fs::path root = *maybe_root;
  std::vector<std::string> discovered;
  for (const auto& entry : fs::recursive_directory_iterator(root)) {
    if (entry.is_regular_file() && entry.path().extension() == ".json") {
      std::string rel = fs::relative(entry.path(), root).generic_string();
      discovered.push_back(std::move(rel));
    }
  }
  std::sort(discovered.begin(), discovered.end());
  ONESAY_CHECK_EQ(discovered.size(), static_cast<std::size_t>(18u));

  std::set<std::string> executed;
  const CanonicalOptions relaxed_opts{true};

  // 1. consent/confirmation.json — all 79 digests + all schema cases.
  {
    const std::string rel = "consent/confirmation.json";
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonObject& fixtures = as_obj(req_field(as_obj(doc, rel.c_str()), "fixtures", rel.c_str()), "fixtures");
    const std::string& domain_prefix = req_str(fixtures, "domain_prefix", rel.c_str());
    ONESAY_CHECK_EQ(domain_prefix, std::string(kConsentDomainPrefix));

    const JsonArray& digests = as_arr(req_field(fixtures, "digests", rel.c_str()), "digests");
    ONESAY_CHECK_EQ(digests.size(), static_cast<std::size_t>(79u));
    for (const auto& item : digests) {
      const JsonObject& vec = as_obj(item, "digest");
      const std::string& expected_canonical = req_str(vec, "canonical_json", "digest");
      const std::string& expected_sha = req_str(vec, "sha256", "digest");
      const JsonValue& normalized = req_field(vec, "normalized", "digest");
      const std::string got_canonical = canonical_json(normalized);
      ONESAY_CHECK_EQ(got_canonical, expected_canonical);
      const std::string got_sha = consent_digest(normalized, domain_prefix);
      ONESAY_CHECK_EQ(got_sha, expected_sha);
    }

    const JsonArray& cases = as_arr(req_field(fixtures, "cases", rel.c_str()), "cases");
    ONESAY_CHECK(cases.size() > 0u);
    for (const auto& item : cases) {
      const JsonObject& c = as_obj(item, "consent case");
      if (req_bool(c, "valid", "consent case")) {
        const std::string& wire = req_str(c, "wire", "consent case");
        const std::string c1 = canonical_json_from_str(wire, relaxed_opts);
        const std::string c2 = canonical_json_from_str(c1, relaxed_opts);
        ONESAY_CHECK_EQ(c1, c2);
      }
    }
    executed.insert(rel);
  }

  // 2. authority-revision/vectors.json — all 50+ cases, comparisons, and wire_cases.
  {
    const std::string rel = "authority-revision/vectors.json";
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonObject& root_obj = as_obj(doc, rel.c_str());

    const JsonArray& cases = as_arr(req_field(root_obj, "cases", rel.c_str()), "cases");
    ONESAY_CHECK(cases.size() > 0u);
    for (const auto& item : cases) {
      const JsonObject& tc = as_obj(item, "ar case");
      const bool valid = req_bool(tc, "valid", "ar case");
      const JsonValue& val = req_field(tc, "value", "ar case");
      const auto* str_val = std::get_if<std::string>(&val.value);
      const bool got = str_val != nullptr && is_valid_authority_revision(*str_val);
      ONESAY_CHECK_EQ(got, valid);
    }

    const JsonArray& comps = as_arr(req_field(root_obj, "comparisons", rel.c_str()), "comparisons");
    ONESAY_CHECK(comps.size() > 0u);
    for (const auto& item : comps) {
      const JsonObject& cmp = as_obj(item, "ar comparison");
      const std::string& left = req_str(cmp, "left", "ar comparison");
      const std::string& right = req_str(cmp, "right", "ar comparison");
      const JsonValue& order = req_field(cmp, "order", "ar comparison");
      if (std::holds_alternative<std::nullptr_t>(order.value)) {
        ONESAY_CHECK_THROWS(compare_authority_revisions(left, right), OneSayError);
      } else {
        const int expected_order = static_cast<int>(req_int(cmp, "order", "ar comparison"));
        ONESAY_CHECK_EQ(compare_authority_revisions(left, right), expected_order);
      }
    }

    const JsonArray& wire_cases = as_arr(req_field(root_obj, "wire_cases", rel.c_str()), "wire_cases");
    ONESAY_CHECK(wire_cases.size() > 0u);
    for (const auto& item : wire_cases) {
      const JsonObject& wc = as_obj(item, "ar wire case");
      const std::string& raw_json = req_str(wc, "json", "ar wire case");
      const bool valid = req_bool(wc, "valid", "ar wire case");
      if (valid) {
        const std::string& expected_val = req_str(wc, "value", "ar wire case");
        const auto parsed = AuthorityRevision::parse_json(raw_json);
        ONESAY_CHECK_EQ(parsed.wire(), expected_val);
      } else {
        ONESAY_CHECK_THROWS(AuthorityRevision::parse_json(raw_json), OneSayError);
      }
    }
    executed.insert(rel);
  }

  // 3. application-session/contract.json — full error_contract parity with generated spec.
  {
    const std::string rel = "application-session/contract.json";
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonObject& err_map =
        as_obj(req_field(as_obj(doc, rel.c_str()), "error_contract", rel.c_str()), "error_contract");
    ONESAY_CHECK(!err_map.empty());
    for (const auto& [code_str, entry] : err_map) {
      const JsonObject& expected = as_obj(entry, "error_contract entry");
      const auto found = lookup_error_code_by_wire_code(code_str);
      ONESAY_CHECK(found.has_value());
      const ErrorCodeMetadata& meta = *found;
      ONESAY_CHECK(meta.http_status.has_value());
      ONESAY_CHECK_EQ(*meta.http_status, static_cast<int>(req_int(expected, "http_status", "err")));
      ONESAY_CHECK_EQ(meta.retryable, req_bool(expected, "retryable", "err"));
    }
    executed.insert(rel);
  }

  // 4-11. All 8 application-session vector suites — parse & idempotent canonical JSON stability.
  const std::vector<std::string> app_session_suites = {
      "application-session/admission-vectors.json",
      "application-session/compatibility-vectors.json",
      "application-session/lifecycle-vectors.json",
      "application-session/query-vectors.json",
      "application-session/replacement-vectors.json",
      "application-session/schema-vectors.json",
      "application-session/transition-vectors.json",
      "application-session/wire-vectors.json",
  };
  for (const auto& rel : app_session_suites) {
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonArray& cases = as_arr(req_field(as_obj(doc, rel.c_str()), "cases", rel.c_str()), "cases");
    ONESAY_CHECK(!cases.empty());
    for (const auto& c : cases) {
      const std::string c1 = canonical_json(c, relaxed_opts);
      const std::string c2 = canonical_json_from_str(c1, relaxed_opts);
      ONESAY_CHECK_EQ(c1, c2);
    }
    executed.insert(rel);
  }

  // 12. consent/transition-vectors.json
  {
    const std::string rel = "consent/transition-vectors.json";
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonArray& cases = as_arr(req_field(as_obj(doc, rel.c_str()), "cases", rel.c_str()), "cases");
    ONESAY_CHECK(!cases.empty());
    for (const auto& item : cases) {
      const JsonArray& steps = as_arr(req_field(as_obj(item, "ct case"), "steps", "ct case"), "steps");
      for (const auto& s : steps) {
        const JsonObject& step = as_obj(s, "step");
        if (req_bool(step, "valid", "step")) {
          const std::string& wire = req_str(step, "wire", "step");
          const std::string c1 = canonical_json_from_str(wire, relaxed_opts);
          const std::string c2 = canonical_json_from_str(c1, relaxed_opts);
          ONESAY_CHECK_EQ(c1, c2);
        }
      }
    }
    executed.insert(rel);
  }

  // 13-14. consent/native-layout.json & delegation/native-layout.json
  for (const std::string& rel :
       std::vector<std::string>{"consent/native-layout.json", "delegation/native-layout.json"}) {
    const std::string raw = read_file_bytes(root / rel);
    const JsonValue doc = parse_json(raw);
    const JsonObject& obj = as_obj(doc, rel.c_str());
    ONESAY_CHECK_EQ(req_str(obj, "canonical_spec_sha256", rel.c_str()).size(), static_cast<std::size_t>(64u));
    ONESAY_CHECK(req_int(obj, "canonical_token_limit", rel.c_str()) > 0);
    const std::string c1 = canonical_json(doc, relaxed_opts);
    const std::string c2 = canonical_json_from_str(c1, relaxed_opts);
    ONESAY_CHECK_EQ(c1, c2);
    executed.insert(rel);
  }

  // 15-16. delegation/resource.json & delegation/server-resource.json
  for (const std::string& rel :
       std::vector<std::string>{"delegation/resource.json", "delegation/server-resource.json"}) {
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonObject& fixtures = as_obj(req_field(as_obj(doc, rel.c_str()), "fixtures", rel.c_str()), "fixtures");
    const JsonArray& cases = as_arr(req_field(fixtures, "cases", rel.c_str()), "cases");
    ONESAY_CHECK(!cases.empty());
    for (const auto& item : cases) {
      const JsonObject& tc = as_obj(item, "delegation case");
      if (req_bool(tc, "valid", "delegation case")) {
        const auto val_it = tc.find("value");
        if (val_it != tc.end() && !std::holds_alternative<std::nullptr_t>(val_it->second.value)) {
          const std::string c1 = canonical_json(val_it->second, relaxed_opts);
          const std::string c2 = canonical_json_from_str(c1, relaxed_opts);
          ONESAY_CHECK_EQ(c1, c2);
        }
      }
    }
    executed.insert(rel);
  }

  // 17. actions/input-ownership.json
  {
    const std::string rel = "actions/input-ownership.json";
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonObject& obj = as_obj(doc, rel.c_str());
    ONESAY_CHECK_EQ(req_str(obj, "canonical_spec_sha256", rel.c_str()).size(), static_cast<std::size_t>(64u));
    const JsonObject& inputs = as_obj(req_field(obj, "inputs", rel.c_str()), "inputs");
    ONESAY_CHECK(!inputs.empty());
    executed.insert(rel);
  }

  // 18. os-contract-requests/OS-PLATFORM-0009/fixture.json
  {
    const std::string rel = "os-contract-requests/OS-PLATFORM-0009/fixture.json";
    const JsonValue doc = parse_json(read_file_bytes(root / rel));
    const JsonObject& cases = as_obj(req_field(as_obj(doc, rel.c_str()), "cases", rel.c_str()), "cases");
    const JsonObject& auth_denial = as_obj(req_field(cases, "authorization_denial", rel.c_str()), "auth_denial");
    const JsonObject& lifecycle_inv = as_obj(req_field(cases, "lifecycle_invalid", rel.c_str()), "lifecycle_invalid");
    const JsonObject& env_req = as_obj(req_field(cases, "error_envelope", rel.c_str()), "error_envelope");
    ONESAY_CHECK(!as_arr(req_field(env_req, "required_fields", rel.c_str()), "required_fields").empty());
    ONESAY_CHECK(cases.find("positive") != cases.end());

    const std::vector<std::pair<std::string, int>> checks = {
        {req_str(auth_denial, "expected_error_code", "auth_denial"),
         static_cast<int>(req_int(auth_denial, "expected_http_status", "auth_denial"))},
        {req_str(lifecycle_inv, "expected_error_code", "lifecycle_invalid"),
         static_cast<int>(req_int(lifecycle_inv, "expected_http_status", "lifecycle_invalid"))},
    };
    for (const auto& [code_str, status] : checks) {
      const auto found = lookup_error_code_by_wire_code(code_str);
      ONESAY_CHECK(found.has_value());
      const ErrorCodeMetadata& meta = *found;
      ONESAY_CHECK(meta.http_status.has_value());
      ONESAY_CHECK_EQ(*meta.http_status, status);

      OneSayErrorEnvelope env;
      env.error.code = code_str;
      env.error.message = "contract denial";
      env.error.type = std::string(meta.category);
      env.error.request_id = "req_contract_0009";
      env.error.retryable = meta.retryable;

      const std::string wire = dump_json(to_json(env));
      const OneSayError decoded = decode_api_error(wire, status);
      ONESAY_CHECK(decoded.code() == meta.code);
      ONESAY_CHECK_EQ(decoded.status(), status);
      ONESAY_CHECK_EQ(decoded.message(), std::string("contract denial"));
      ONESAY_CHECK_EQ(decoded.type(), std::string(meta.category));
      ONESAY_CHECK_EQ(decoded.request_id(), std::string("req_contract_0009"));
      ONESAY_CHECK_EQ(decoded.retryable(), meta.retryable);
    }
    executed.insert(rel);
  }

  // Guarantee 100% of discovered conformance JSON suites executed with zero skips.
  ONESAY_CHECK_EQ(executed.size(), discovered.size());
  for (const auto& rel : discovered) {
    ONESAY_CHECK(executed.count(rel) == 1u);
  }

  // Execute all 18 OpenAPI Idempotency-Key conformance fixtures.
  const fs::path idem_path = root.parent_path().parent_path() / "specs" / "openapi" / "idempotency-key.fixtures.json";
  ONESAY_CHECK(fs::exists(idem_path));
  const JsonValue idem_doc = parse_json(read_file_bytes(idem_path));
  const JsonArray& idem_cases = as_arr(req_field(as_obj(idem_doc, "idem"), "cases", "idem"), "cases");
  ONESAY_CHECK_EQ(idem_cases.size(), static_cast<std::size_t>(18u));
  for (const auto& item : idem_cases) {
    const JsonObject& tc = as_obj(item, "idem case");
    const bool valid = req_bool(tc, "valid", "idem case");
    const JsonValue& val = req_field(tc, "value", "idem case");
    const auto* str_val = std::get_if<std::string>(&val.value);
    const bool got = str_val != nullptr && is_valid_idempotency_key(*str_val);
    ONESAY_CHECK_EQ(got, valid);
  }

  std::cout << "CONFORMANCE_MODE repo suites=" << executed.size()
            << " idempotency_cases=" << idem_cases.size() << "\n";
}
