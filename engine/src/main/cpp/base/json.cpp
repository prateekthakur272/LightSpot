#include "base/json.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace lightspot {

const std::string& Json::emptyString() { static const std::string s; return s; }
const Json::Array& Json::emptyArray() { static const Array a; return a; }
const Json::Object& Json::emptyObject() { static const Object o; return o; }

const Json& Json::operator[](const std::string& key) const {
  static const Json null;
  if (!isObject()) return null;
  auto it = obj_.find(key);
  return it == obj_.end() ? null : it->second;
}

Json& Json::set(const std::string& key, Json v) {
  if (type_ != Type::Object) { *this = Json::object(); }
  obj_[key] = std::move(v);
  return *this;
}

Json& Json::push(Json v) {
  if (type_ != Type::Array) { *this = Json::array(); }
  arr_.push_back(std::move(v));
  return *this;
}

bool Json::operator==(const Json& o) const {
  if (type_ != o.type_) return false;
  switch (type_) {
    case Type::Null: return true;
    case Type::Bool: return bool_ == o.bool_;
    case Type::Number: return num_ == o.num_;
    case Type::String: return str_ == o.str_;
    case Type::Array: return arr_ == o.arr_;
    case Type::Object: return obj_ == o.obj_;
  }
  return false;
}

// ---------------------------------------------------------------- dump

namespace {

void dumpString(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out += '"';
}

void dumpNumber(std::string& out, double d) {
  if (!std::isfinite(d)) { out += "null"; return; }
  if (d == 0) { out += "0"; return; }  // also normalizes -0
  char buf[40];
  if (std::floor(d) == d && std::fabs(d) < 1e15) {
    std::snprintf(buf, sizeof buf, "%.0f", d);
  } else {
    // Shortest representation that round-trips.
    std::snprintf(buf, sizeof buf, "%.15g", d);
    if (std::strtod(buf, nullptr) != d) std::snprintf(buf, sizeof buf, "%.17g", d);
  }
  out += buf;
}

void newline(std::string& out, int indent, int depth) {
  out += '\n';
  out.append(static_cast<size_t>(indent) * depth, ' ');
}

}  // namespace

void Json::dumpTo(std::string& out, int indent, int depth) const {
  switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += bool_ ? "true" : "false"; break;
    case Type::Number: dumpNumber(out, num_); break;
    case Type::String: dumpString(out, str_); break;
    case Type::Array: {
      if (arr_.empty()) { out += "[]"; break; }
      out += '[';
      for (size_t i = 0; i < arr_.size(); ++i) {
        if (i) out += ',';
        if (indent >= 0) newline(out, indent, depth + 1);
        arr_[i].dumpTo(out, indent, depth + 1);
      }
      if (indent >= 0) newline(out, indent, depth);
      out += ']';
      break;
    }
    case Type::Object: {
      if (obj_.empty()) { out += "{}"; break; }
      out += '{';
      bool first = true;
      for (const auto& [k, v] : obj_) {
        if (!first) out += ',';
        first = false;
        if (indent >= 0) newline(out, indent, depth + 1);
        dumpString(out, k);
        out += indent >= 0 ? ": " : ":";
        v.dumpTo(out, indent, depth + 1);
      }
      if (indent >= 0) newline(out, indent, depth);
      out += '}';
      break;
    }
  }
}

std::string Json::dump(int indent) const {
  std::string out;
  dumpTo(out, indent, 0);
  return out;
}

// --------------------------------------------------------------- parse

namespace {

constexpr int kMaxDepth = 64;  // imported documents are untrusted input

class Parser {
 public:
  explicit Parser(std::string_view t) : s_(t) {}

  Result<Json> run() {
    skipWs();
    auto v = value(0);
    if (!v) return v;
    skipWs();
    if (pos_ != s_.size()) return fail("trailing characters");
    return v;
  }

 private:
  Error fail(const std::string& m) const {
    return makeError(ErrorCode::ParseError, "JSON: " + m + " at offset " + std::to_string(pos_));
  }
  void skipWs() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\t' || s_[pos_] == '\r')) ++pos_;
  }
  bool eat(char c) {
    if (pos_ < s_.size() && s_[pos_] == c) { ++pos_; return true; }
    return false;
  }
  bool literal(std::string_view lit) {
    if (s_.substr(pos_, lit.size()) == lit) { pos_ += lit.size(); return true; }
    return false;
  }

  Result<Json> value(int depth) {
    if (depth > kMaxDepth) return fail("nesting too deep");
    if (pos_ >= s_.size()) return fail("unexpected end");
    char c = s_[pos_];
    if (c == '{') return object(depth);
    if (c == '[') return array(depth);
    if (c == '"') {
      auto s = str();
      if (!s) return s.error();
      return Json(s.take());
    }
    if (literal("true")) return Json(true);
    if (literal("false")) return Json(false);
    if (literal("null")) return Json();
    return number();
  }

  Result<Json> number() {
    size_t start = pos_;
    if (eat('-')) {}
    if (pos_ >= s_.size()) return fail("bad number");
    if (s_[pos_] == '0') { ++pos_; }
    else if (s_[pos_] >= '1' && s_[pos_] <= '9') { while (pos_ < s_.size() && isDigit(s_[pos_])) ++pos_; }
    else return fail("unexpected character");
    if (eat('.')) {
      if (pos_ >= s_.size() || !isDigit(s_[pos_])) return fail("bad number");
      while (pos_ < s_.size() && isDigit(s_[pos_])) ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-')) ++pos_;
      if (pos_ >= s_.size() || !isDigit(s_[pos_])) return fail("bad number");
      while (pos_ < s_.size() && isDigit(s_[pos_])) ++pos_;
    }
    std::string tmp(s_.substr(start, pos_ - start));
    double d = std::strtod(tmp.c_str(), nullptr);
    if (!std::isfinite(d)) return fail("number out of range");
    return Json(d);
  }
  static bool isDigit(char c) { return c >= '0' && c <= '9'; }

  static void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }

  bool hex4(uint32_t& out) {
    if (pos_ + 4 > s_.size()) return false;
    out = 0;
    for (int i = 0; i < 4; ++i) {
      char c = s_[pos_++];
      out <<= 4;
      if (c >= '0' && c <= '9') out |= c - '0';
      else if (c >= 'a' && c <= 'f') out |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F') out |= c - 'A' + 10;
      else return false;
    }
    return true;
  }

  Result<std::string> str() {
    ++pos_;  // opening quote
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) return fail("unterminated string");
      unsigned char c = s_[pos_++];
      if (c == '"') return out;
      if (c < 0x20) return fail("control character in string");
      if (c != '\\') { out += static_cast<char>(c); continue; }
      if (pos_ >= s_.size()) return fail("bad escape");
      char e = s_[pos_++];
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          uint32_t cp;
          if (!hex4(cp)) return fail("bad \\u escape");
          if (cp >= 0xD800 && cp < 0xDC00) {
            uint32_t lo;
            if (!(literal("\\u") && hex4(lo)) || lo < 0xDC00 || lo > 0xDFFF) return fail("bad surrogate pair");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return fail("lone surrogate");
          }
          appendUtf8(out, cp);
          break;
        }
        default: return fail("bad escape");
      }
    }
  }

  Result<Json> array(int depth) {
    ++pos_;
    Json::Array arr;
    skipWs();
    if (eat(']')) return Json(std::move(arr));
    while (true) {
      skipWs();
      auto v = value(depth + 1);
      if (!v) return v;
      arr.push_back(v.take());
      skipWs();
      if (eat(',')) continue;
      if (eat(']')) return Json(std::move(arr));
      return fail("expected ',' or ']'");
    }
  }

  Result<Json> object(int depth) {
    ++pos_;
    Json::Object obj;
    skipWs();
    if (eat('}')) return Json(std::move(obj));
    while (true) {
      skipWs();
      if (pos_ >= s_.size() || s_[pos_] != '"') return fail("expected string key");
      auto k = str();
      if (!k) return k.error();
      skipWs();
      if (!eat(':')) return fail("expected ':'");
      skipWs();
      auto v = value(depth + 1);
      if (!v) return v;
      obj[k.take()] = v.take();
      skipWs();
      if (eat(',')) continue;
      if (eat('}')) return Json(std::move(obj));
      return fail("expected ',' or '}'");
    }
  }

  std::string_view s_;
  size_t pos_ = 0;
};

}  // namespace

Result<Json> Json::parse(std::string_view text) { return Parser(text).run(); }

}  // namespace lightspot
