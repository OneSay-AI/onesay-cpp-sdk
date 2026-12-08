// Second translation unit including every public OneSay C++17 header to prove
// zero ODR violations and complete-type JsonValue / JsonArrayBox / JsonObjectBox semantics.

#include "onesay/onesay.hpp"
#include "test_framework.hpp"

#include <utility>

namespace onesay_test {

bool verify_second_tu_odr() {
  using namespace onesay::control::generated;

  const auto prod = OneSayEnvironment::production();
  if (prod.base_url() != "https://api.onesay.com") return false;
  if (prod.api_base_url() != "https://api.onesay.com/v1") return false;

  const auto custom = OneSayEnvironment::custom("https://eu-west.invalid/v1/");
  if (custom.base_url() != "https://eu-west.invalid") return false;

  if (all_operations().size() != kOperationCount) return false;
  if (all_error_codes().size() != kErrorCodeCount) return false;

  // Verify complete-type boxed JSON container deep-copy, move, and equality across TUs.
  JsonObject inner;
  inner["n"] = JsonValue(static_cast<std::int64_t>(42));
  inner["ok"] = JsonValue(true);
  JsonArray list;
  list.push_back(JsonValue("hello"));
  list.push_back(JsonValue(inner));
  JsonObject root;
  root["items"] = JsonValue(list);
  JsonValue a(root);
  JsonValue b(a); // deep copy
  if (a != b) return false;
  JsonValue c(std::move(b)); // move
  if (a != c) return false;

  const std::string canonical = onesay::control::canonical_json(a);
  if (canonical != "{\"items\":[\"hello\",{\"n\":42,\"ok\":true}]}") return false;

  return true;
}

} // namespace onesay_test
