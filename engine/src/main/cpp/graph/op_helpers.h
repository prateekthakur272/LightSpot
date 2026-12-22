// Shared helpers for registering operations (internal to graph/).
#pragma once

#include <algorithm>
#include <cmath>

#include "graph/registry.h"

namespace lightspot::ops {

// Declarative description of a clamped numeric parameter.
struct Spec { const char* name; double def, lo, hi; };

inline double num(const Json& p, const char* key, double def, double lo, double hi) {
  const Json& v = p[key];
  if (!v.isNumber() || !std::isfinite(v.number())) return def;
  return std::clamp(v.number(), lo, hi);
}

inline Result<Json> checkObject(const Json& p) {
  if (!p.isObject() && !p.isNull()) return makeError(ErrorCode::InvalidArgument, "parameters must be an object");
  return Json::object();
}

template <size_t N>
Result<Json> norm(const Json& p, const Spec (&s)[N]) {
  auto base = checkObject(p);
  if (!base) return base;
  Json out = base.take();
  for (const Spec& sp : s) out.set(sp.name, num(p, sp.name, sp.def, sp.lo, sp.hi));
  return out;
}

template <size_t N>
bool isDef(const Json& n, const Spec (&s)[N]) {
  for (const Spec& sp : s) if (n[sp.name].number(sp.def) != sp.def) return false;
  return true;
}

inline Result<ImagePtr> wrap(Result<MutableImagePtr> r) {
  if (!r) return r.error();
  return ImagePtr(r.take());
}

// Registered in builtin_ops_extra.cpp.
void registerDetailAndLocalOps(OperationRegistry& r);
// Registered in builtin_ops_creative.cpp (Snapseed-style tools).
void registerCreativeOps(OperationRegistry& r);
// Registered in builtin_ops_lightroom.cpp (Lightroom-style develop tools).
void registerLightroomOps(OperationRegistry& r);
// Registered in builtin_ops_advanced.cpp (noise reduction, deblur, skin smoothing, red-eye).
void registerAdvancedOps(OperationRegistry& r);

}  // namespace lightspot::ops
