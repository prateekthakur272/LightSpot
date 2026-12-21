// Lightweight error handling for the engine. No exceptions cross the public API.
#pragma once

#include <cassert>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace lightspot {

enum class ErrorCode {
  InvalidArgument,
  UnsupportedFormat,
  DecodeFailed,
  EncodeFailed,
  IoError,
  OutOfMemory,
  Cancelled,
  NotFound,
  ParseError,
  Internal,
};

struct Error {
  ErrorCode code = ErrorCode::Internal;
  std::string message;
};

inline Error makeError(ErrorCode code, std::string message) {
  return Error{code, std::move(message)};
}

// Result of an operation that returns no value.
class Status {
 public:
  Status() = default;
  Status(Error e) : error_(std::move(e)), ok_(false) {}
  static Status Ok() { return Status(); }
  bool ok() const { return ok_; }
  explicit operator bool() const { return ok_; }
  const Error& error() const { return error_; }

 private:
  Error error_;
  bool ok_ = true;
};

// Either a T or an Error.
template <class T>
class Result {
 public:
  Result(Error e) : v_(std::move(e)) {}
  template <class U, class = std::enable_if_t<
                         std::is_convertible_v<U&&, T> &&
                         !std::is_same_v<std::decay_t<U>, Error> &&
                         !std::is_same_v<std::decay_t<U>, Result>>>
  Result(U&& v) : v_(T(std::forward<U>(v))) {}

  bool ok() const { return v_.index() == 0; }
  explicit operator bool() const { return ok(); }

  T& value() & { assert(ok()); return std::get<0>(v_); }
  const T& value() const& { assert(ok()); return std::get<0>(v_); }
  T take() { assert(ok()); return std::move(std::get<0>(v_)); }
  const Error& error() const { assert(!ok()); return std::get<1>(v_); }

 private:
  std::variant<T, Error> v_;
};

}  // namespace lightspot
