// Small JSON value type with deterministic (sorted-key) serialization.
// Used for edit documents and operation parameters.
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "base/result.h"

namespace lightspot {

class Json {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };
  using Array = std::vector<Json>;
  using Object = std::map<std::string, Json>;

  Json() = default;
  Json(std::nullptr_t) {}
  Json(bool b) : type_(Type::Bool), bool_(b) {}
  Json(double d) : type_(Type::Number), num_(d) {}
  Json(int i) : type_(Type::Number), num_(i) {}
  Json(long long i) : type_(Type::Number), num_(static_cast<double>(i)) {}
  Json(const char* s) : type_(Type::String), str_(s) {}
  Json(std::string s) : type_(Type::String), str_(std::move(s)) {}
  Json(Array a) : type_(Type::Array), arr_(std::move(a)) {}
  Json(Object o) : type_(Type::Object), obj_(std::move(o)) {}

  static Json array() { return Json(Array{}); }
  static Json object() { return Json(Object{}); }

  Type type() const { return type_; }
  bool isNull() const { return type_ == Type::Null; }
  bool isBool() const { return type_ == Type::Bool; }
  bool isNumber() const { return type_ == Type::Number; }
  bool isString() const { return type_ == Type::String; }
  bool isArray() const { return type_ == Type::Array; }
  bool isObject() const { return type_ == Type::Object; }

  // Lenient accessors: return the fallback when the type does not match.
  double number(double fallback = 0) const { return isNumber() ? num_ : fallback; }
  bool boolean(bool fallback = false) const { return isBool() ? bool_ : fallback; }
  const std::string& string() const { return isString() ? str_ : emptyString(); }
  std::string string(const std::string& fallback) const { return isString() ? str_ : fallback; }
  const Array& items() const { return isArray() ? arr_ : emptyArray(); }
  const Object& members() const { return isObject() ? obj_ : emptyObject(); }

  // Object member lookup; returns a null Json when absent or not an object.
  const Json& operator[](const std::string& key) const;
  bool has(const std::string& key) const { return isObject() && obj_.count(key) > 0; }

  // Mutators convert a null value into the needed container.
  Json& set(const std::string& key, Json v);
  Json& push(Json v);

  bool operator==(const Json& o) const;
  bool operator!=(const Json& o) const { return !(*this == o); }

  // indent < 0 -> compact. Keys are always sorted, so output is canonical.
  std::string dump(int indent = -1) const;
  static Result<Json> parse(std::string_view text);

 private:
  static const std::string& emptyString();
  static const Array& emptyArray();
  static const Object& emptyObject();
  void dumpTo(std::string& out, int indent, int depth) const;

  Type type_ = Type::Null;
  bool bool_ = false;
  double num_ = 0;
  std::string str_;
  Array arr_;
  Object obj_;
};

}  // namespace lightspot
