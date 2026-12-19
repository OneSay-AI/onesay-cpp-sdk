#include "onesay/control/json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

#include "onesay/control/errors.hpp"

namespace onesay::control {

namespace {

using generated::JsonArray;
using generated::JsonArrayBox;
using generated::JsonObject;
using generated::JsonObjectBox;
using generated::JsonValue;

void append_utf8_codepoint(std::string& out, std::uint32_t cp) {
  if (cp <= 0x7fu) {
    out.push_back(static_cast<char>(cp));
  } else if (cp <= 0x7ffu) {
    out.push_back(static_cast<char>(0xc0u | (cp >> 6)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
  } else if (cp <= 0xffffu) {
    out.push_back(static_cast<char>(0xe0u | (cp >> 12)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
  } else {
    out.push_back(static_cast<char>(0xf0u | (cp >> 18)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3fu)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3fu)));
  }
}

class JsonParser {
 public:
  explicit JsonParser(std::string_view input) : src_(input) {}

  JsonValue parse_root() {
    if (!is_valid_utf8(src_)) {
      throw OneSayError::invalid_input(
          "input is not valid UTF-8 JSON",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    skip_ws();
    JsonValue val = parse_value(0u);
    skip_ws();
    if (pos_ != src_.size()) {
      throw OneSayError::invalid_input(
          "input JSON contains trailing data",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    return val;
  }

 private:
  void skip_ws() noexcept {
    while (pos_ < src_.size()) {
      const char c = src_[pos_];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  JsonValue parse_value(std::size_t depth) {
    if (pos_ >= src_.size()) {
      throw OneSayError::invalid_input(
          "unexpected end of JSON input",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    const char c = src_[pos_];
    if (c == '{') return parse_object(depth);
    if (c == '[') return parse_array(depth);
    if (c == '"') return JsonValue(parse_string());
    if (c == 't') return parse_literal("true", JsonValue(true));
    if (c == 'f') return parse_literal("false", JsonValue(false));
    if (c == 'n') return parse_literal("null", JsonValue(nullptr));
    if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
    throw OneSayError::invalid_input(
        "unexpected token in JSON input",
        generated::ErrorCode::ConsentRequestMismatch);
  }

  JsonValue parse_literal(std::string_view lit, JsonValue value) {
    if (src_.substr(pos_, lit.size()) != lit) {
      throw OneSayError::invalid_input(
          "invalid JSON literal",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    pos_ += lit.size();
    return value;
  }

  JsonValue parse_object(std::size_t depth) {
    if (depth >= kMaxJsonDepth) {
      throw OneSayError::invalid_input(
          "JSON nesting depth exceeds maximum limit",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    ++pos_; // '{'
    skip_ws();
    JsonObject obj;
    if (pos_ < src_.size() && src_[pos_] == '}') {
      ++pos_;
      return JsonValue(std::move(obj));
    }
    while (true) {
      skip_ws();
      if (pos_ >= src_.size() || src_[pos_] != '"') {
        throw OneSayError::invalid_input(
            "expected string key in JSON object",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      std::string key = parse_string();
      skip_ws();
      if (pos_ >= src_.size() || src_[pos_] != ':') {
        throw OneSayError::invalid_input(
            "expected ':' after JSON object key",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      ++pos_;
      skip_ws();
      JsonValue val = parse_value(depth + 1u);
      obj[std::move(key)] = std::move(val);
      skip_ws();
      if (pos_ >= src_.size()) {
        throw OneSayError::invalid_input(
            "unterminated JSON object",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      if (src_[pos_] == '}') {
        ++pos_;
        break;
      }
      if (src_[pos_] != ',') {
        throw OneSayError::invalid_input(
            "expected ',' or '}' in JSON object",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      ++pos_;
    }
    return JsonValue(std::move(obj));
  }

  JsonValue parse_array(std::size_t depth) {
    if (depth >= kMaxJsonDepth) {
      throw OneSayError::invalid_input(
          "JSON nesting depth exceeds maximum limit",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    ++pos_; // '['
    skip_ws();
    JsonArray arr;
    if (pos_ < src_.size() && src_[pos_] == ']') {
      ++pos_;
      return JsonValue(std::move(arr));
    }
    while (true) {
      skip_ws();
      arr.push_back(parse_value(depth + 1u));
      skip_ws();
      if (pos_ >= src_.size()) {
        throw OneSayError::invalid_input(
            "unterminated JSON array",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      if (src_[pos_] == ']') {
        ++pos_;
        break;
      }
      if (src_[pos_] != ',') {
        throw OneSayError::invalid_input(
            "expected ',' or ']' in JSON array",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      ++pos_;
    }
    return JsonValue(std::move(arr));
  }

  std::uint16_t parse_hex4() {
    if (pos_ + 4u > src_.size()) {
      throw OneSayError::invalid_input(
          "incomplete \\u escape in JSON string",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    std::uint16_t val = 0u;
    for (std::size_t i = 0; i < 4u; ++i) {
      const char ch = src_[pos_++];
      std::uint16_t digit = 0u;
      if (ch >= '0' && ch <= '9') {
        digit = static_cast<std::uint16_t>(ch - '0');
      } else if (ch >= 'a' && ch <= 'f') {
        digit = static_cast<std::uint16_t>(10 + (ch - 'a'));
      } else if (ch >= 'A' && ch <= 'F') {
        digit = static_cast<std::uint16_t>(10 + (ch - 'A'));
      } else {
        throw OneSayError::invalid_input(
            "invalid hex digit in \\u escape",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      val = static_cast<std::uint16_t>((val << 4) | digit);
    }
    return val;
  }

  std::string parse_string() {
    ++pos_; // '"'
    std::string out;
    while (pos_ < src_.size()) {
      const auto uc = static_cast<unsigned char>(src_[pos_]);
      if (uc == '"') {
        ++pos_;
        return out;
      }
      if (uc < 0x20u) {
        throw OneSayError::invalid_input(
            "unescaped control character in JSON string",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      if (uc == '\\') {
        ++pos_;
        if (pos_ >= src_.size()) {
          throw OneSayError::invalid_input(
              "unterminated escape in JSON string",
              generated::ErrorCode::ConsentRequestMismatch);
        }
        const char esc = src_[pos_++];
        switch (esc) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            const std::uint16_t u1 = parse_hex4();
            if (u1 >= 0xd800u && u1 <= 0xdbffu) {
              if (pos_ + 2u > src_.size() || src_[pos_] != '\\' || src_[pos_ + 1u] != 'u') {
                throw OneSayError::invalid_input(
                    "unpaired high surrogate in JSON string",
                    generated::ErrorCode::ConsentRequestMismatch);
              }
              pos_ += 2u;
              const std::uint16_t u2 = parse_hex4();
              if (u2 < 0xdc00u || u2 > 0xdfffu) {
                throw OneSayError::invalid_input(
                    "invalid low surrogate in JSON string",
                    generated::ErrorCode::ConsentRequestMismatch);
              }
              const std::uint32_t cp = 0x10000u
                  + ((static_cast<std::uint32_t>(u1 - 0xd800u) << 10)
                     | static_cast<std::uint32_t>(u2 - 0xdc00u));
              append_utf8_codepoint(out, cp);
            } else if (u1 >= 0xdc00u && u1 <= 0xdfffu) {
              throw OneSayError::invalid_input(
                  "unpaired low surrogate in JSON string",
                  generated::ErrorCode::ConsentRequestMismatch);
            } else {
              append_utf8_codepoint(out, static_cast<std::uint32_t>(u1));
            }
            break;
          }
          default:
            throw OneSayError::invalid_input(
                "invalid escape sequence in JSON string",
                generated::ErrorCode::ConsentRequestMismatch);
        }
      } else {
        out.push_back(static_cast<char>(uc));
        ++pos_;
      }
    }
    throw OneSayError::invalid_input(
        "unterminated JSON string",
        generated::ErrorCode::ConsentRequestMismatch);
  }

  JsonValue parse_number() {
    const std::size_t start = pos_;
    bool neg = false;
    if (src_[pos_] == '-') {
      neg = true;
      ++pos_;
      if (pos_ >= src_.size()) {
        throw OneSayError::invalid_input(
            "invalid JSON number",
            generated::ErrorCode::ConsentRequestMismatch);
      }
    }
    if (src_[pos_] == '0') {
      ++pos_;
      if (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
        throw OneSayError::invalid_input(
            "leading zeros are not allowed in JSON numbers",
            generated::ErrorCode::ConsentRequestMismatch);
      }
    } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
      while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
        ++pos_;
      }
    } else {
      throw OneSayError::invalid_input(
          "invalid JSON number",
          generated::ErrorCode::ConsentRequestMismatch);
    }

    bool is_float = false;
    if (pos_ < src_.size() && src_[pos_] == '.') {
      is_float = true;
      ++pos_;
      if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
        throw OneSayError::invalid_input(
            "invalid fraction in JSON number",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
        ++pos_;
      }
    }
    if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
      is_float = true;
      ++pos_;
      if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
        ++pos_;
      }
      if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') {
        throw OneSayError::invalid_input(
            "invalid exponent in JSON number",
            generated::ErrorCode::ConsentRequestMismatch);
      }
      while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') {
        ++pos_;
      }
    }

    const std::string_view token = src_.substr(start, pos_ - start);
    if (!is_float) {
      if (token == "-0") {
        return JsonValue(-0.0);
      }
      // Exact int64 parse.
      std::uint64_t acc = 0u;
      const std::uint64_t limit = neg
          ? (static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1u)
          : static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
      bool overflow = false;
      for (std::size_t i = neg ? 1u : 0u; i < token.size(); ++i) {
        const auto digit = static_cast<std::uint64_t>(token[i] - '0');
        if (acc > (limit - digit) / 10u) {
          overflow = true;
          break;
        }
        acc = acc * 10u + digit;
      }
      if (!overflow) {
        if (!neg) {
          return JsonValue(static_cast<std::int64_t>(acc));
        }
        if (acc == static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1u) {
          return JsonValue(std::numeric_limits<std::int64_t>::min());
        }
        return JsonValue(-static_cast<std::int64_t>(acc));
      }
    }

    std::istringstream iss{std::string(token)};
    iss.imbue(std::locale::classic());
    double d = 0.0;
    if (!(iss >> d) || !iss.eof() || !std::isfinite(d)) {
      throw OneSayError::invalid_input(
          "JSON number out of finite floating-point range",
          generated::ErrorCode::ConsentRequestMismatch);
    }
    return JsonValue(d);
  }

  std::string_view src_;
  std::size_t pos_{0u};
};

void append_json_string(std::string& out, std::string_view s) {
  out.push_back('"');
  for (char ch : s) {
    const auto uc = static_cast<unsigned char>(ch);
    switch (uc) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (uc < 0x20u) {
          char esc[8]{};
          std::snprintf(esc, sizeof(esc), "\\u%04x", static_cast<unsigned int>(uc));
          out += esc;
        } else {
          out.push_back(ch);
        }
        break;
    }
  }
  out.push_back('"');
}

void dump_json_impl(std::string& out, const JsonValue& v) {
  if (std::holds_alternative<std::nullptr_t>(v.value)) {
    out += "null";
  } else if (const auto* b = std::get_if<bool>(&v.value)) {
    out += (*b ? "true" : "false");
  } else if (const auto* iv = std::get_if<std::int64_t>(&v.value)) {
    out += std::to_string(*iv);
  } else if (const auto* dv = std::get_if<double>(&v.value)) {
    if (!std::isfinite(*dv)) {
      throw OneSayError::invalid_input("JSON does not permit NaN or infinite numbers");
    }
    if (*dv == 0.0) {
      out += "0";
    } else {
      constexpr double kMaxSafe = 9007199254740991.0;
      if (std::trunc(*dv) == *dv && *dv >= -kMaxSafe && *dv <= kMaxSafe) {
        out += std::to_string(static_cast<std::int64_t>(*dv));
      } else {
        std::ostringstream oss;
        oss.imbue(std::locale::classic());
        oss << std::setprecision(17) << *dv;
        out += oss.str();
      }
    }
  } else if (const auto* sv = std::get_if<std::string>(&v.value)) {
    append_json_string(out, *sv);
  } else if (const auto* av = std::get_if<JsonArrayBox>(&v.value)) {
    out.push_back('[');
    const auto& items = av->get();
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (i > 0u) out.push_back(',');
      dump_json_impl(out, items[i]);
    }
    out.push_back(']');
  } else if (const auto* ov = std::get_if<JsonObjectBox>(&v.value)) {
    out.push_back('{');
    const auto& entries = ov->get();
    bool first = true;
    for (const auto& kv : entries) {
      if (!first) out.push_back(',');
      first = false;
      append_json_string(out, kv.first);
      out.push_back(':');
      dump_json_impl(out, kv.second);
    }
    out.push_back('}');
  }
}

const JsonObject& expect_object(const JsonValue& v, std::string_view ctx) {
  const auto* box = std::get_if<JsonObjectBox>(&v.value);
  if (!box) {
    throw OneSayError::response_invalid("expected JSON object for " + std::string(ctx));
  }
  return box->get();
}

const JsonArray& expect_array(const JsonValue& v, std::string_view ctx) {
  const auto* box = std::get_if<JsonArrayBox>(&v.value);
  if (!box) {
    throw OneSayError::response_invalid("expected JSON array for " + std::string(ctx));
  }
  return box->get();
}

const JsonValue* find_field(const JsonObject& obj, const std::string& key) {
  const auto it = obj.find(key);
  if (it == obj.end()) return nullptr;
  return &it->second;
}

std::string req_string(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const JsonValue* v = find_field(obj, key);
  if (!v) {
    throw OneSayError::response_invalid("missing required string field '" + key + "' in " + std::string(ctx));
  }
  const auto* s = std::get_if<std::string>(&v->value);
  if (!s) {
    throw OneSayError::response_invalid("field '" + key + "' must be a string in " + std::string(ctx));
  }
  return *s;
}

std::string opt_string_or_empty(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const JsonValue* v = find_field(obj, key);
  if (!v || std::holds_alternative<std::nullptr_t>(v->value)) return {};
  const auto* s = std::get_if<std::string>(&v->value);
  if (!s) {
    throw OneSayError::response_invalid("field '" + key + "' must be a string in " + std::string(ctx));
  }
  return *s;
}

std::optional<std::string> opt_string(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const JsonValue* v = find_field(obj, key);
  if (!v || std::holds_alternative<std::nullptr_t>(v->value)) return std::nullopt;
  const auto* s = std::get_if<std::string>(&v->value);
  if (!s) {
    throw OneSayError::response_invalid("field '" + key + "' must be a string or null in " + std::string(ctx));
  }
  return *s;
}

bool req_bool(const JsonObject& obj, const std::string& key, std::string_view ctx, bool default_val = false, bool required = true) {
  const JsonValue* v = find_field(obj, key);
  if (!v || std::holds_alternative<std::nullptr_t>(v->value)) {
    if (required) {
      throw OneSayError::response_invalid("missing required boolean field '" + key + "' in " + std::string(ctx));
    }
    return default_val;
  }
  const auto* b = std::get_if<bool>(&v->value);
  if (!b) {
    throw OneSayError::response_invalid("field '" + key + "' must be a boolean in " + std::string(ctx));
  }
  return *b;
}

std::optional<bool> opt_bool(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const JsonValue* v = find_field(obj, key);
  if (!v || std::holds_alternative<std::nullptr_t>(v->value)) return std::nullopt;
  const auto* b = std::get_if<bool>(&v->value);
  if (!b) {
    throw OneSayError::response_invalid("field '" + key + "' must be a boolean or null in " + std::string(ctx));
  }
  return *b;
}

std::int64_t req_int64(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const JsonValue* v = find_field(obj, key);
  if (!v) {
    throw OneSayError::response_invalid("missing required integer field '" + key + "' in " + std::string(ctx));
  }
  if (const auto* iv = std::get_if<std::int64_t>(&v->value)) {
    return *iv;
  }
  if (const auto* dv = std::get_if<double>(&v->value)) {
    if (std::isfinite(*dv) && std::trunc(*dv) == *dv
        && *dv >= -9007199254740991.0 && *dv <= 9007199254740991.0) {
      return static_cast<std::int64_t>(*dv);
    }
  }
  throw OneSayError::response_invalid("field '" + key + "' must be an integer in " + std::string(ctx));
}

std::optional<std::int64_t> opt_int64(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const JsonValue* v = find_field(obj, key);
  if (!v || std::holds_alternative<std::nullptr_t>(v->value)) return std::nullopt;
  return req_int64(obj, key, ctx);
}

std::int32_t req_int32(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  const std::int64_t v = req_int64(obj, key, ctx);
  if (v < std::numeric_limits<std::int32_t>::min() || v > std::numeric_limits<std::int32_t>::max()) {
    throw OneSayError::response_invalid("field '" + key + "' out of int32 range in " + std::string(ctx));
  }
  return static_cast<std::int32_t>(v);
}

std::map<std::string, std::string> opt_string_map(const JsonObject& obj, const std::string& key, std::string_view ctx) {
  std::map<std::string, std::string> out;
  const JsonValue* v = find_field(obj, key);
  if (!v || std::holds_alternative<std::nullptr_t>(v->value)) return out;
  const auto& m = expect_object(*v, ctx);
  for (const auto& kv : m) {
    const auto* s = std::get_if<std::string>(&kv.second.value);
    if (!s) {
      throw OneSayError::response_invalid("map field '" + key + "' values must be strings in " + std::string(ctx));
    }
    out[kv.first] = *s;
  }
  return out;
}

} // namespace

bool is_valid_utf8(std::string_view input) noexcept {
  std::size_t i = 0u;
  const std::size_t n = input.size();
  while (i < n) {
    const auto b0 = static_cast<unsigned char>(input[i]);
    if (b0 <= 0x7fu) {
      ++i;
      continue;
    }
    if (b0 >= 0xc2u && b0 <= 0xdfu) {
      if (i + 1u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      if ((b1 & 0xc0u) != 0x80u) return false;
      i += 2u;
      continue;
    }
    if (b0 == 0xe0u) {
      if (i + 2u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      const auto b2 = static_cast<unsigned char>(input[i + 2u]);
      if (b1 < 0xa0u || b1 > 0xbfu || (b2 & 0xc0u) != 0x80u) return false;
      i += 3u;
      continue;
    }
    if ((b0 >= 0xe1u && b0 <= 0xecu) || (b0 >= 0xeeu && b0 <= 0xefu)) {
      if (i + 2u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      const auto b2 = static_cast<unsigned char>(input[i + 2u]);
      if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u) return false;
      i += 3u;
      continue;
    }
    if (b0 == 0xedu) {
      if (i + 2u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      const auto b2 = static_cast<unsigned char>(input[i + 2u]);
      if (b1 < 0x80u || b1 > 0x9fu || (b2 & 0xc0u) != 0x80u) return false;
      i += 3u;
      continue;
    }
    if (b0 == 0xf0u) {
      if (i + 3u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      const auto b2 = static_cast<unsigned char>(input[i + 2u]);
      const auto b3 = static_cast<unsigned char>(input[i + 3u]);
      if (b1 < 0x90u || b1 > 0xbfu || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
      i += 4u;
      continue;
    }
    if (b0 >= 0xf1u && b0 <= 0xf3u) {
      if (i + 3u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      const auto b2 = static_cast<unsigned char>(input[i + 2u]);
      const auto b3 = static_cast<unsigned char>(input[i + 3u]);
      if ((b1 & 0xc0u) != 0x80u || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
      i += 4u;
      continue;
    }
    if (b0 == 0xf4u) {
      if (i + 3u >= n) return false;
      const auto b1 = static_cast<unsigned char>(input[i + 1u]);
      const auto b2 = static_cast<unsigned char>(input[i + 2u]);
      const auto b3 = static_cast<unsigned char>(input[i + 3u]);
      if (b1 < 0x80u || b1 > 0x8fu || (b2 & 0xc0u) != 0x80u || (b3 & 0xc0u) != 0x80u) return false;
      i += 4u;
      continue;
    }
    return false;
  }
  return true;
}

JsonValue parse_json(std::string_view input) {
  JsonParser parser(input);
  return parser.parse_root();
}

std::string dump_json(const JsonValue& value) {
  std::string out;
  dump_json_impl(out, value);
  return out;
}

// --- DTO Serializers ---

JsonValue to_json(const generated::VisitorContentConsentDecisionInput& v) {
  JsonObject obj;
  obj["decision"] = v.decision;
  if (v.notice_version.has_value()) {
    obj["notice_version"] = *v.notice_version;
  }
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::AgentCallJoinRequest& v) {
  JsonObject obj;
  obj["join_secret"] = v.join_secret;
  obj["display_name"] = v.display_name;
  if (v.rejoin_secret.has_value()) {
    obj["rejoin_secret"] = *v.rejoin_secret;
  }
  if (v.visitor_content_consent.has_value()) {
    obj["visitor_content_consent"] = to_json(*v.visitor_content_consent);
  }
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::VisitorConsentRequest& v) {
  JsonObject obj;
  obj["join_secret"] = v.join_secret;
  obj["rejoin_secret"] = v.rejoin_secret;
  if (v.notice_version.has_value()) {
    obj["notice_version"] = *v.notice_version;
  }
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::VisitorConsentWithdrawRequest& v) {
  JsonObject obj;
  obj["join_secret"] = v.join_secret;
  obj["rejoin_secret"] = v.rejoin_secret;
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::RTCConnectionAgentOptions& v) {
  JsonObject obj;
  obj["mode"] = v.mode;
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::RTCConnectionCreateRequest& v) {
  JsonObject obj;
  obj["room_id"] = v.room_id;
  obj["app_session_id"] = v.app_session_id;
  if (v.media_encryption.has_value()) {
    obj["media_encryption"] = *v.media_encryption;
  }
  if (v.microphone_source_id.has_value()) {
    obj["microphone_source_id"] = *v.microphone_source_id;
  }
  if (v.agent.has_value()) {
    obj["agent"] = to_json(*v.agent);
  }
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::DeviceAgentCallStartRequest& v) {
  JsonObject obj;
  obj["agent_profile"] = v.agent_profile;
  if (v.source_id.has_value()) {
    obj["source_id"] = *v.source_id;
  }
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::DevicePairingStartRequest& v) {
  JsonObject obj;
  obj["hardware_id"] = v.hardware_id;
  obj["board_family"] = v.board_family;
  obj["model"] = v.model;
  if (v.gateway_host.has_value()) obj["gateway_host"] = *v.gateway_host;
  if (v.firmware_version.has_value()) obj["firmware_version"] = *v.firmware_version;
  if (v.hardware_variant.has_value()) obj["hardware_variant"] = *v.hardware_variant;
  if (v.application_type.has_value()) obj["application_type"] = *v.application_type;
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::DevicePairingPollRequest& v) {
  JsonObject obj;
  obj["device_code"] = v.device_code;
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::DevicePairingConfirmRequest& v) {
  JsonObject obj;
  obj["user_code"] = v.user_code;
  obj["workspace_mode"] = v.workspace_mode;
  if (v.project_id.has_value()) obj["project_id"] = *v.project_id;
  if (v.environment_id.has_value()) obj["environment_id"] = *v.environment_id;
  if (v.device_name.has_value()) obj["device_name"] = *v.device_name;
  if (v.transfer_confirmed.has_value()) obj["transfer_confirmed"] = *v.transfer_confirmed;
  if (v.copy_configuration.has_value()) obj["copy_configuration"] = *v.copy_configuration;
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::DeviceProvisioningExchangeRequest& v) {
  JsonObject obj;
  obj["provisioning_code"] = v.provisioning_code;
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::OneSayErrorDetail& v) {
  JsonObject obj;
  obj["code"] = v.code;
  obj["message"] = v.message;
  obj["type"] = v.type;
  obj["request_id"] = v.request_id;
  obj["retryable"] = v.retryable;
  if (v.details.has_value()) {
    obj["details"] = JsonValue(*v.details);
  }
  return JsonValue(std::move(obj));
}

JsonValue to_json(const generated::OneSayErrorEnvelope& v) {
  JsonObject obj;
  obj["error"] = to_json(v.error);
  return JsonValue(std::move(obj));
}

// --- DTO Deserializers ---

generated::OneSayErrorDetail error_detail_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "OneSayErrorDetail");
  generated::OneSayErrorDetail out;
  out.code = req_string(obj, "code", "OneSayErrorDetail");
  out.message = req_string(obj, "message", "OneSayErrorDetail");
  out.type = opt_string_or_empty(obj, "type", "OneSayErrorDetail");
  out.request_id = opt_string_or_empty(obj, "request_id", "OneSayErrorDetail");
  out.retryable = req_bool(obj, "retryable", "OneSayErrorDetail", false, false);
  if (const JsonValue* det = find_field(obj, "details"); det && !std::holds_alternative<std::nullptr_t>(det->value)) {
    out.details = expect_object(*det, "OneSayErrorDetail.details");
  }
  return out;
}

generated::OneSayErrorEnvelope error_envelope_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "OneSayErrorEnvelope");
  const JsonValue* err_val = find_field(obj, "error");
  if (!err_val) {
    throw OneSayError::response_invalid("missing 'error' field in OneSayErrorEnvelope");
  }
  generated::OneSayErrorEnvelope out;
  out.error = error_detail_from_json(*err_val);
  return out;
}

generated::RTCConnectionMaterial rtc_connection_material_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCConnectionMaterial");
  generated::RTCConnectionMaterial out;
  out.type = req_string(obj, "type", "RTCConnectionMaterial");
  out.server_url = req_string(obj, "server_url", "RTCConnectionMaterial");
  out.access_token = req_string(obj, "access_token", "RTCConnectionMaterial");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "RTCConnectionMaterial");
  return out;
}

generated::RTCConnectionCapabilities rtc_connection_capabilities_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCConnectionCapabilities");
  generated::RTCConnectionCapabilities out;
  out.audio = req_bool(obj, "audio", "RTCConnectionCapabilities", false, false);
  out.data_packets = req_bool(obj, "data_packets", "RTCConnectionCapabilities", false, false);
  out.data_tracks = req_bool(obj, "data_tracks", "RTCConnectionCapabilities", false, false);
  out.e2ee = req_bool(obj, "e2ee", "RTCConnectionCapabilities", false, false);
  return out;
}

generated::RTCPublicationBindingMaterial rtc_publication_binding_material_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCPublicationBindingMaterial");
  generated::RTCPublicationBindingMaterial out;
  out.type = opt_string_or_empty(obj, "type", "RTCPublicationBindingMaterial");
  out.bind_handle = opt_string_or_empty(obj, "bind_handle", "RTCPublicationBindingMaterial");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "RTCPublicationBindingMaterial");
  return out;
}

generated::RTCMicrophonePublication rtc_microphone_publication_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMicrophonePublication");
  generated::RTCMicrophonePublication out;
  out.publication_id = opt_string_or_empty(obj, "publication_id", "RTCMicrophonePublication");
  if (const JsonValue* bm = find_field(obj, "binding_material"); bm && !std::holds_alternative<std::nullptr_t>(bm->value)) {
    out.binding_material = rtc_publication_binding_material_from_json(*bm);
  }
  return out;
}

generated::AgentCallJoinResource agent_call_join_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "AgentCallJoinResource");
  generated::AgentCallJoinResource out;
  out.agent_call_link_id = opt_string_or_empty(obj, "agent_call_link_id", "AgentCallJoinResource");
  out.connection_id = req_string(obj, "connection_id", "AgentCallJoinResource");
  out.room_id = req_string(obj, "room_id", "AgentCallJoinResource");
  out.participant_id = opt_string_or_empty(obj, "participant_id", "AgentCallJoinResource");
  out.service_kind = opt_string_or_empty(obj, "service_kind", "AgentCallJoinResource");
  out.connection_generation = opt_int64(obj, "connection_generation", "AgentCallJoinResource").value_or(0);
  out.state = req_string(obj, "state", "AgentCallJoinResource");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "AgentCallJoinResource");
  out.revoked_at = opt_string(obj, "revoked_at", "AgentCallJoinResource");
  const JsonValue* cm = find_field(obj, "connection_material");
  if (!cm) {
    throw OneSayError::response_invalid("missing 'connection_material' in AgentCallJoinResource");
  }
  out.connection_material = rtc_connection_material_from_json(*cm);
  if (const JsonValue* cap = find_field(obj, "capabilities"); cap && !std::holds_alternative<std::nullptr_t>(cap->value)) {
    out.capabilities = rtc_connection_capabilities_from_json(*cap);
  }
  if (const JsonValue* mp = find_field(obj, "microphone_publication"); mp && !std::holds_alternative<std::nullptr_t>(mp->value)) {
    out.microphone_publication = rtc_microphone_publication_from_json(*mp);
  }
  out.rejoin_secret = opt_string(obj, "rejoin_secret", "AgentCallJoinResource");
  if (const auto raw_state = opt_string(obj, "content_consent_state", "AgentCallJoinResource"); raw_state.has_value()) {
    try {
      out.content_consent_state = generated::visitor_content_consent_state_from_wire_value(*raw_state);
    } catch (const std::invalid_argument& e) {
      throw OneSayError::response_invalid(e.what());
    }
  }
  out.content_consent_epoch = opt_int64(obj, "content_consent_epoch", "AgentCallJoinResource");
  return out;
}

generated::AgentCallJoinResponse agent_call_join_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "AgentCallJoinResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in AgentCallJoinResponse");
  generated::AgentCallJoinResponse out;
  out.data = agent_call_join_resource_from_json(*data);
  return out;
}

generated::VisitorContentConsentResource visitor_content_consent_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "VisitorContentConsentResource");
  generated::VisitorContentConsentResource out;
  out.visitor_content_consent_id = opt_string_or_empty(obj, "visitor_content_consent_id", "VisitorContentConsentResource");
  out.room_id = req_string(obj, "room_id", "VisitorContentConsentResource");
  out.agent_call_link_id = opt_string(obj, "agent_call_link_id", "VisitorContentConsentResource");
  out.purpose = opt_string_or_empty(obj, "purpose", "VisitorContentConsentResource");
  const std::string raw_state = req_string(obj, "state", "VisitorContentConsentResource");
  try {
    out.state = generated::visitor_content_consent_state_from_wire_value(raw_state);
  } catch (const std::invalid_argument& e) {
    throw OneSayError::response_invalid(e.what());
  }
  out.consent_epoch = req_int64(obj, "consent_epoch", "VisitorContentConsentResource");
  out.notice_version = opt_string(obj, "notice_version", "VisitorContentConsentResource");
  out.granted_at = opt_string(obj, "granted_at", "VisitorContentConsentResource");
  out.withdrawn_at = opt_string(obj, "withdrawn_at", "VisitorContentConsentResource");
  out.updated_at = opt_string_or_empty(obj, "updated_at", "VisitorContentConsentResource");
  return out;
}

generated::VisitorConsentResponse visitor_consent_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "VisitorConsentResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in VisitorConsentResponse");
  generated::VisitorConsentResponse out;
  out.data = visitor_content_consent_resource_from_json(*data);
  return out;
}

generated::RTCConnectionResource rtc_connection_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCConnectionResource");
  generated::RTCConnectionResource out;
  out.connection_id = req_string(obj, "connection_id", "RTCConnectionResource");
  out.room_id = req_string(obj, "room_id", "RTCConnectionResource");
  out.participant_id = opt_string_or_empty(obj, "participant_id", "RTCConnectionResource");
  out.app_session_id = opt_string_or_empty(obj, "app_session_id", "RTCConnectionResource");
  out.service_kind = opt_string_or_empty(obj, "service_kind", "RTCConnectionResource");
  out.connection_generation = opt_int64(obj, "connection_generation", "RTCConnectionResource").value_or(0);
  out.state = req_string(obj, "state", "RTCConnectionResource");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "RTCConnectionResource");
  out.revoked_at = opt_string(obj, "revoked_at", "RTCConnectionResource");
  return out;
}

generated::RTCConnectionResponse rtc_connection_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCConnectionResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in RTCConnectionResponse");
  generated::RTCConnectionResponse out;
  out.data = rtc_connection_resource_from_json(*data);
  return out;
}

generated::RTCConnectionAdmissionResource rtc_connection_admission_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCConnectionAdmissionResource");
  generated::RTCConnectionAdmissionResource out;
  out.connection_id = req_string(obj, "connection_id", "RTCConnectionAdmissionResource");
  out.room_id = req_string(obj, "room_id", "RTCConnectionAdmissionResource");
  out.participant_id = opt_string_or_empty(obj, "participant_id", "RTCConnectionAdmissionResource");
  out.app_session_id = opt_string_or_empty(obj, "app_session_id", "RTCConnectionAdmissionResource");
  out.service_kind = opt_string_or_empty(obj, "service_kind", "RTCConnectionAdmissionResource");
  out.connection_generation = opt_int64(obj, "connection_generation", "RTCConnectionAdmissionResource").value_or(0);
  out.state = req_string(obj, "state", "RTCConnectionAdmissionResource");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "RTCConnectionAdmissionResource");
  out.revoked_at = opt_string(obj, "revoked_at", "RTCConnectionAdmissionResource");
  const JsonValue* cm = find_field(obj, "connection_material");
  if (!cm) throw OneSayError::response_invalid("missing 'connection_material' in RTCConnectionAdmissionResource");
  out.connection_material = rtc_connection_material_from_json(*cm);
  if (const JsonValue* cap = find_field(obj, "capabilities"); cap && !std::holds_alternative<std::nullptr_t>(cap->value)) {
    out.capabilities = rtc_connection_capabilities_from_json(*cap);
  }
  if (const JsonValue* mp = find_field(obj, "microphone_publication"); mp && !std::holds_alternative<std::nullptr_t>(mp->value)) {
    out.microphone_publication = rtc_microphone_publication_from_json(*mp);
  }
  out.agent_execution_id = opt_string(obj, "agent_execution_id", "RTCConnectionAdmissionResource");
  return out;
}

generated::RTCConnectionCreateResponse rtc_connection_create_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCConnectionCreateResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in RTCConnectionCreateResponse");
  generated::RTCConnectionCreateResponse out;
  out.data = rtc_connection_admission_resource_from_json(*data);
  return out;
}

generated::RTCRoomPreparationAcceptedResource rtc_room_preparation_accepted_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCRoomPreparationAcceptedResource");
  generated::RTCRoomPreparationAcceptedResource out;
  out.room_id = req_string(obj, "room_id", "RTCRoomPreparationAcceptedResource");
  out.state = req_string(obj, "state", "RTCRoomPreparationAcceptedResource");
  out.retry_after_ms = req_int32(obj, "retry_after_ms", "RTCRoomPreparationAcceptedResource");
  return out;
}

generated::RTCRoomPreparationAcceptedResponse rtc_room_preparation_accepted_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCRoomPreparationAcceptedResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in RTCRoomPreparationAcceptedResponse");
  generated::RTCRoomPreparationAcceptedResponse out;
  out.data = rtc_room_preparation_accepted_resource_from_json(*data);
  return out;
}

generated::RTCPublicationAdmissionResource rtc_publication_admission_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCPublicationAdmissionResource");
  generated::RTCPublicationAdmissionResource out;
  out.publication_id = opt_string_or_empty(obj, "publication_id", "RTCPublicationAdmissionResource");
  out.signal_id = opt_string_or_empty(obj, "signal_id", "RTCPublicationAdmissionResource");
  out.room_id = opt_string_or_empty(obj, "room_id", "RTCPublicationAdmissionResource");
  out.participant_id = opt_string_or_empty(obj, "participant_id", "RTCPublicationAdmissionResource");
  out.source_id = opt_string_or_empty(obj, "source_id", "RTCPublicationAdmissionResource");
  out.connection_id = opt_string_or_empty(obj, "connection_id", "RTCPublicationAdmissionResource");
  out.connection_generation = opt_int64(obj, "connection_generation", "RTCPublicationAdmissionResource").value_or(0);
  out.publication_generation = opt_int64(obj, "publication_generation", "RTCPublicationAdmissionResource").value_or(0);
  out.profile = opt_string_or_empty(obj, "profile", "RTCPublicationAdmissionResource");
  out.media_direction = opt_string_or_empty(obj, "media_direction", "RTCPublicationAdmissionResource");
  out.desired_state = opt_string_or_empty(obj, "desired_state", "RTCPublicationAdmissionResource");
  out.state = opt_string_or_empty(obj, "state", "RTCPublicationAdmissionResource");
  out.authority_expires_at = opt_string_or_empty(obj, "authority_expires_at", "RTCPublicationAdmissionResource");
  out.requested_end_at = opt_string(obj, "requested_end_at", "RTCPublicationAdmissionResource");
  out.started_at = opt_string(obj, "started_at", "RTCPublicationAdmissionResource");
  out.ended_at = opt_string(obj, "ended_at", "RTCPublicationAdmissionResource");
  if (const JsonValue* bm = find_field(obj, "binding_material"); bm && !std::holds_alternative<std::nullptr_t>(bm->value)) {
    out.binding_material = rtc_publication_binding_material_from_json(*bm);
  }
  return out;
}

generated::RTCMediaKeyEntry rtc_media_key_entry_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMediaKeyEntry");
  generated::RTCMediaKeyEntry out;
  out.epoch = req_int64(obj, "epoch", "RTCMediaKeyEntry");
  out.key_index = req_int32(obj, "key_index", "RTCMediaKeyEntry");
  out.starts_at = req_string(obj, "starts_at", "RTCMediaKeyEntry");
  out.ends_at = req_string(obj, "ends_at", "RTCMediaKeyEntry");
  out.key = req_string(obj, "key", "RTCMediaKeyEntry");
  return out;
}

generated::RTCMediaKeyGeneration rtc_media_key_generation_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMediaKeyGeneration");
  generated::RTCMediaKeyGeneration out;
  out.key_generation = req_int64(obj, "key_generation", "RTCMediaKeyGeneration");
  out.key_index = req_int32(obj, "key_index", "RTCMediaKeyGeneration");
  out.key = req_string(obj, "key", "RTCMediaKeyGeneration");
  return out;
}

generated::RTCMediaKeySender rtc_media_key_sender_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMediaKeySender");
  generated::RTCMediaKeySender out;
  out.publisher_identity = req_string(obj, "publisher_identity", "RTCMediaKeySender");
  if (const JsonValue* keys = find_field(obj, "keys"); keys && !std::holds_alternative<std::nullptr_t>(keys->value)) {
    std::vector<generated::RTCMediaKeyEntry> parsed;
    for (const auto& item : expect_array(*keys, "RTCMediaKeySender.keys")) {
      parsed.push_back(rtc_media_key_entry_from_json(item));
    }
    out.keys = std::move(parsed);
  }
  if (const JsonValue* ck = find_field(obj, "current_key"); ck && !std::holds_alternative<std::nullptr_t>(ck->value)) {
    out.current_key = rtc_media_key_generation_from_json(*ck);
  }
  return out;
}

generated::RTCMediaKeyReceiver rtc_media_key_receiver_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMediaKeyReceiver");
  generated::RTCMediaKeyReceiver out;
  out.publication_id = opt_string(obj, "publication_id", "RTCMediaKeyReceiver");
  out.publisher_identity = req_string(obj, "publisher_identity", "RTCMediaKeyReceiver");
  if (const JsonValue* keys = find_field(obj, "keys"); keys && !std::holds_alternative<std::nullptr_t>(keys->value)) {
    std::vector<generated::RTCMediaKeyEntry> parsed;
    for (const auto& item : expect_array(*keys, "RTCMediaKeyReceiver.keys")) {
      parsed.push_back(rtc_media_key_entry_from_json(item));
    }
    out.keys = std::move(parsed);
  }
  if (const JsonValue* ck = find_field(obj, "current_key"); ck && !std::holds_alternative<std::nullptr_t>(ck->value)) {
    out.current_key = rtc_media_key_generation_from_json(*ck);
  }
  return out;
}

generated::RTCMediaKeysResource rtc_media_keys_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMediaKeysResource");
  generated::RTCMediaKeysResource out;
  out.connection_id = req_string(obj, "connection_id", "RTCMediaKeysResource");
  out.connection_generation = req_int64(obj, "connection_generation", "RTCMediaKeysResource");
  out.media_encryption = req_string(obj, "media_encryption", "RTCMediaKeysResource");
  out.key_model = opt_string(obj, "key_model", "RTCMediaKeysResource");
  out.root_version = opt_string_or_empty(obj, "root_version", "RTCMediaKeysResource");
  out.issued_at = opt_string_or_empty(obj, "issued_at", "RTCMediaKeysResource");
  out.expires_at = opt_string(obj, "expires_at", "RTCMediaKeysResource");
  if (const JsonValue* sender = find_field(obj, "sender"); sender && !std::holds_alternative<std::nullptr_t>(sender->value)) {
    out.sender = rtc_media_key_sender_from_json(*sender);
  }
  if (const JsonValue* recs = find_field(obj, "receivers"); recs && !std::holds_alternative<std::nullptr_t>(recs->value)) {
    for (const auto& item : expect_array(*recs, "RTCMediaKeysResource.receivers")) {
      out.receivers.push_back(rtc_media_key_receiver_from_json(item));
    }
  }
  return out;
}

generated::RTCMediaKeysResponse rtc_media_keys_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "RTCMediaKeysResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in RTCMediaKeysResponse");
  generated::RTCMediaKeysResponse out;
  out.data = rtc_media_keys_resource_from_json(*data);
  return out;
}

generated::DeviceAgentCallResource device_agent_call_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DeviceAgentCallResource");
  generated::DeviceAgentCallResource out;
  out.room_id = req_string(obj, "room_id", "DeviceAgentCallResource");
  out.app_session_id = opt_string_or_empty(obj, "app_session_id", "DeviceAgentCallResource");
  const JsonValue* conn = find_field(obj, "connection");
  if (!conn) throw OneSayError::response_invalid("missing 'connection' in DeviceAgentCallResource");
  out.connection = rtc_connection_admission_resource_from_json(*conn);
  if (const JsonValue* pub = find_field(obj, "publication"); pub && !std::holds_alternative<std::nullptr_t>(pub->value)) {
    out.publication = rtc_publication_admission_resource_from_json(*pub);
  }
  return out;
}

generated::DeviceAgentCallResponse device_agent_call_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DeviceAgentCallResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DeviceAgentCallResponse");
  generated::DeviceAgentCallResponse out;
  out.data = device_agent_call_resource_from_json(*data);
  return out;
}

generated::DeviceAgentCallState device_agent_call_state_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DeviceAgentCallState");
  generated::DeviceAgentCallState out;
  out.id = opt_string_or_empty(obj, "id", "DeviceAgentCallState");
  out.state = req_string(obj, "state", "DeviceAgentCallState");
  out.room_id = req_string(obj, "room_id", "DeviceAgentCallState");
  out.end_reason = opt_string(obj, "end_reason", "DeviceAgentCallState");
  return out;
}

generated::DeviceAgentCallListResponse device_agent_call_list_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DeviceAgentCallListResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DeviceAgentCallListResponse");
  generated::DeviceAgentCallListResponse out;
  for (const auto& item : expect_array(*data, "DeviceAgentCallListResponse.data")) {
    out.data.push_back(device_agent_call_state_from_json(item));
  }
  return out;
}

generated::DeviceSummary device_summary_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DeviceSummary");
  generated::DeviceSummary out;
  out.id = req_string(obj, "id", "DeviceSummary");
  out.project_id = opt_string_or_empty(obj, "project_id", "DeviceSummary");
  out.environment_id = opt_string_or_empty(obj, "environment_id", "DeviceSummary");
  out.application_id = opt_string_or_empty(obj, "application_id", "DeviceSummary");
  out.name = opt_string_or_empty(obj, "name", "DeviceSummary");
  out.model = opt_string_or_empty(obj, "model", "DeviceSummary");
  out.status = opt_string_or_empty(obj, "status", "DeviceSummary");
  out.firmware_version = opt_string_or_empty(obj, "firmware_version", "DeviceSummary");
  out.sdk_version = opt_string_or_empty(obj, "sdk_version", "DeviceSummary");
  out.metadata = opt_string_map(obj, "metadata", "DeviceSummary");
  out.created_at = opt_string_or_empty(obj, "created_at", "DeviceSummary");
  out.updated_at = opt_string_or_empty(obj, "updated_at", "DeviceSummary");
  out.last_seen_at = opt_string(obj, "last_seen_at", "DeviceSummary");
  out.revoked_at = opt_string(obj, "revoked_at", "DeviceSummary");
  return out;
}

generated::DeviceListResponse device_list_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DeviceListResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DeviceListResponse");
  generated::DeviceListResponse out;
  for (const auto& item : expect_array(*data, "DeviceListResponse.data")) {
    out.data.push_back(device_summary_from_json(item));
  }
  out.next_cursor = opt_string(obj, "next_cursor", "DeviceListResponse");
  out.has_more = req_bool(obj, "has_more", "DeviceListResponse", false, false);
  return out;
}

generated::MyDeviceSummary my_device_summary_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "MyDeviceSummary");
  const JsonValue* dev = find_field(obj, "device");
  if (!dev) throw OneSayError::response_invalid("missing 'device' in MyDeviceSummary");
  generated::MyDeviceSummary out;
  out.device = device_summary_from_json(*dev);
  out.organization_id = opt_string_or_empty(obj, "organization_id", "MyDeviceSummary");
  out.organization_name = opt_string_or_empty(obj, "organization_name", "MyDeviceSummary");
  out.project_name = opt_string_or_empty(obj, "project_name", "MyDeviceSummary");
  out.environment_kind = opt_string_or_empty(obj, "environment_kind", "MyDeviceSummary");
  out.is_personal_workspace = req_bool(obj, "is_personal_workspace", "MyDeviceSummary", false, false);
  out.hardware_board_family = opt_string(obj, "hardware_board_family", "MyDeviceSummary");
  out.hardware_short_id = opt_string(obj, "hardware_short_id", "MyDeviceSummary");
  out.paired_by_user_id = opt_string(obj, "paired_by_user_id", "MyDeviceSummary");
  out.standing_delegation_active = opt_bool(obj, "standing_delegation_active", "MyDeviceSummary");
  return out;
}

generated::MyDeviceListResponse my_device_list_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "MyDeviceListResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in MyDeviceListResponse");
  generated::MyDeviceListResponse out;
  for (const auto& item : expect_array(*data, "MyDeviceListResponse.data")) {
    out.data.push_back(my_device_summary_from_json(item));
  }
  return out;
}

generated::DevicePairingWorkspaceSummary device_pairing_workspace_summary_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingWorkspaceSummary");
  generated::DevicePairingWorkspaceSummary out;
  out.organization_id = opt_string_or_empty(obj, "organization_id", "DevicePairingWorkspaceSummary");
  out.organization_name = opt_string_or_empty(obj, "organization_name", "DevicePairingWorkspaceSummary");
  out.is_personal = req_bool(obj, "is_personal", "DevicePairingWorkspaceSummary", false, false);
  out.project_id = opt_string_or_empty(obj, "project_id", "DevicePairingWorkspaceSummary");
  out.project_name = opt_string_or_empty(obj, "project_name", "DevicePairingWorkspaceSummary");
  out.environment_id = opt_string_or_empty(obj, "environment_id", "DevicePairingWorkspaceSummary");
  out.environment_kind = opt_string_or_empty(obj, "environment_kind", "DevicePairingWorkspaceSummary");
  return out;
}

generated::DevicePairingLookupResource device_pairing_lookup_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingLookupResource");
  generated::DevicePairingLookupResource out;
  out.session_id = req_string(obj, "session_id", "DevicePairingLookupResource");
  out.status = req_string(obj, "status", "DevicePairingLookupResource");
  out.application_type = opt_string(obj, "application_type", "DevicePairingLookupResource");
  out.board_family = opt_string_or_empty(obj, "board_family", "DevicePairingLookupResource");
  out.hardware_short_id = opt_string_or_empty(obj, "hardware_short_id", "DevicePairingLookupResource");
  out.model = opt_string_or_empty(obj, "model", "DevicePairingLookupResource");
  out.firmware_version = opt_string(obj, "firmware_version", "DevicePairingLookupResource");
  out.hardware_variant = opt_string(obj, "hardware_variant", "DevicePairingLookupResource");
  out.ownership_state = opt_string_or_empty(obj, "ownership_state", "DevicePairingLookupResource");
  out.existing_device_id = opt_string(obj, "existing_device_id", "DevicePairingLookupResource");
  out.existing_project_id = opt_string(obj, "existing_project_id", "DevicePairingLookupResource");
  out.existing_environment_id = opt_string(obj, "existing_environment_id", "DevicePairingLookupResource");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "DevicePairingLookupResource");
  if (const JsonValue* ws = find_field(obj, "workspaces"); ws && !std::holds_alternative<std::nullptr_t>(ws->value)) {
    for (const auto& item : expect_array(*ws, "DevicePairingLookupResource.workspaces")) {
      out.workspaces.push_back(device_pairing_workspace_summary_from_json(item));
    }
  }
  return out;
}

generated::DevicePairingLookupResponse device_pairing_lookup_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingLookupResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DevicePairingLookupResponse");
  generated::DevicePairingLookupResponse out;
  out.data = device_pairing_lookup_resource_from_json(*data);
  return out;
}

generated::DevicePairingClaimResource device_pairing_claim_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingClaimResource");
  const JsonValue* dev = find_field(obj, "device");
  if (!dev) throw OneSayError::response_invalid("missing 'device' in DevicePairingClaimResource");
  generated::DevicePairingClaimResource out;
  out.session_id = req_string(obj, "session_id", "DevicePairingClaimResource");
  out.status = req_string(obj, "status", "DevicePairingClaimResource");
  out.device = device_summary_from_json(*dev);
  out.organization_id = opt_string_or_empty(obj, "organization_id", "DevicePairingClaimResource");
  out.project_id = opt_string_or_empty(obj, "project_id", "DevicePairingClaimResource");
  out.environment_id = opt_string_or_empty(obj, "environment_id", "DevicePairingClaimResource");
  out.application_id = opt_string_or_empty(obj, "application_id", "DevicePairingClaimResource");
  out.source_id = opt_string(obj, "source_id", "DevicePairingClaimResource");
  out.reused_existing_device = req_bool(obj, "reused_existing_device", "DevicePairingClaimResource", false, false);
  out.standing_consent_required = req_bool(obj, "standing_consent_required", "DevicePairingClaimResource", false, false);
  return out;
}

generated::DevicePairingConfirmResponse device_pairing_confirm_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingConfirmResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DevicePairingConfirmResponse");
  generated::DevicePairingConfirmResponse out;
  out.data = device_pairing_claim_resource_from_json(*data);
  return out;
}

generated::DevicePairingSessionResource device_pairing_session_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingSessionResource");
  generated::DevicePairingSessionResource out;
  out.id = req_string(obj, "id", "DevicePairingSessionResource");
  out.device_code = opt_string_or_empty(obj, "device_code", "DevicePairingSessionResource");
  out.user_code = opt_string_or_empty(obj, "user_code", "DevicePairingSessionResource");
  out.verification_uri = opt_string_or_empty(obj, "verification_uri", "DevicePairingSessionResource");
  out.verification_uri_complete = opt_string_or_empty(obj, "verification_uri_complete", "DevicePairingSessionResource");
  out.hardware_short_id = opt_string_or_empty(obj, "hardware_short_id", "DevicePairingSessionResource");
  out.expires_in = req_int32(obj, "expires_in", "DevicePairingSessionResource");
  out.interval = req_int32(obj, "interval", "DevicePairingSessionResource");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "DevicePairingSessionResource");
  return out;
}

generated::DevicePairingStartResponse device_pairing_start_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingStartResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DevicePairingStartResponse");
  generated::DevicePairingStartResponse out;
  out.data = device_pairing_session_resource_from_json(*data);
  return out;
}

generated::DevicePairingPollResource device_pairing_poll_resource_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingPollResource");
  generated::DevicePairingPollResource out;
  out.status = req_string(obj, "status", "DevicePairingPollResource");
  out.interval = req_int32(obj, "interval", "DevicePairingPollResource");
  out.expires_at = opt_string_or_empty(obj, "expires_at", "DevicePairingPollResource");
  out.device_id = opt_string(obj, "device_id", "DevicePairingPollResource");
  out.device_secret = opt_string(obj, "device_secret", "DevicePairingPollResource");
  out.control_api_url = opt_string(obj, "control_api_url", "DevicePairingPollResource");
  out.gateway_host = opt_string(obj, "gateway_host", "DevicePairingPollResource");
  out.environment_id = opt_string(obj, "environment_id", "DevicePairingPollResource");
  out.project_id = opt_string(obj, "project_id", "DevicePairingPollResource");
  return out;
}

generated::DevicePairingPollResponse device_pairing_poll_response_from_json(const JsonValue& v) {
  const auto& obj = expect_object(v, "DevicePairingPollResponse");
  const JsonValue* data = find_field(obj, "data");
  if (!data) throw OneSayError::response_invalid("missing 'data' in DevicePairingPollResponse");
  generated::DevicePairingPollResponse out;
  out.data = device_pairing_poll_resource_from_json(*data);
  return out;
}

} // namespace onesay::control
