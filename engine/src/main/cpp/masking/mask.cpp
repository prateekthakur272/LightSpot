#include "masking/mask.h"

#include <algorithm>
#include <cmath>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

double num(const Json& p, const char* key, double def, double lo, double hi) {
  const Json& v = p[key];
  if (!v.isNumber() || !std::isfinite(v.number())) return def;
  return std::clamp(v.number(), lo, hi);
}

float smooth(float a, float b, float x) {
  if (b <= a) return x >= b ? 1.0f : 0.0f;
  const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

Result<Json> normalizeComponent(const Json& c) {
  if (!c.isObject()) return makeError(ErrorCode::InvalidArgument, "mask component must be an object");
  const std::string type = c["type"].string();
  Json o = Json::object();
  o.set("type", type);
  const std::string mode = c["mode"].string("add");
  if (mode != "add" && mode != "subtract" && mode != "intersect")
    return makeError(ErrorCode::InvalidArgument, "unknown mask mode '" + mode + "'");
  o.set("mode", mode).set("invert", c["invert"].boolean(false));

  if (type == "linear") {
    o.set("x0", num(c, "x0", 0.5, -1, 2)).set("y0", num(c, "y0", 0.3, -1, 2));
    o.set("x1", num(c, "x1", 0.5, -1, 2)).set("y1", num(c, "y1", 0.7, -1, 2));
  } else if (type == "radial") {
    o.set("cx", num(c, "cx", 0.5, -1, 2)).set("cy", num(c, "cy", 0.5, -1, 2));
    o.set("rx", num(c, "rx", 0.25, 0.001, 2)).set("ry", num(c, "ry", 0.25, 0.001, 2));
    o.set("angle", num(c, "angle", 0, -360, 360)).set("feather", num(c, "feather", 50, 0, 100));
  } else if (type == "brush") {
    Json strokes = Json::array();
    int count = 0;
    for (const Json& s : c["strokes"].items()) {
      if (++count > kMaxBrushStrokes) return makeError(ErrorCode::InvalidArgument, "too many brush strokes");
      if (!s.isObject()) return makeError(ErrorCode::InvalidArgument, "stroke must be an object");
      Json pts = Json::array();
      if (static_cast<int>(s["points"].items().size()) > kMaxStrokePoints)
        return makeError(ErrorCode::InvalidArgument, "brush stroke has too many points");
      for (const Json& p : s["points"].items()) {
        if (!p.isArray() || p.items().size() != 2 || !p.items()[0].isNumber() || !p.items()[1].isNumber() ||
            !std::isfinite(p.items()[0].number()) || !std::isfinite(p.items()[1].number()))
          return makeError(ErrorCode::InvalidArgument, "stroke points must be [x,y] numbers");
        pts.push(Json::array().push(std::clamp(p.items()[0].number(), -1.0, 2.0)).push(std::clamp(p.items()[1].number(), -1.0, 2.0)));
      }
      Json so = Json::object();
      so.set("points", std::move(pts)).set("radius", num(s, "radius", 0.05, 0.001, 0.5));
      so.set("hardness", num(s, "hardness", 0.5, 0, 1)).set("flow", num(s, "flow", 1, 0, 1));
      so.set("erase", s["erase"].boolean(false));
      strokes.push(std::move(so));
    }
    o.set("strokes", std::move(strokes));
  } else if (type == "luminance") {
    const double lo = num(c, "min", 0, 0, 1);
    o.set("min", lo).set("max", num(c, "max", 0.5, lo, 1)).set("feather", num(c, "feather", 0.1, 0, 1));
  } else if (type == "color") {
    o.set("hue", num(c, "hue", 0, 0, 360)).set("range", num(c, "range", 30, 1, 180));
    o.set("minSat", num(c, "minSat", 0.1, 0, 1)).set("feather", num(c, "feather", 50, 0, 100));
  } else {
    return makeError(ErrorCode::InvalidArgument, "unknown mask type '" + type + "'");
  }
  return o;
}

using Plane = std::vector<float>;

Plane renderLinear(const Json& c, const Image& img, const Frame& fr) {
  const int W = img.width(), H = img.height();
  const float FW = static_cast<float>(fr.fullW), FH = static_cast<float>(fr.fullH);
  const float x0 = c["x0"].number() * FW, y0 = c["y0"].number() * FH;
  float dx = c["x1"].number() * FW - x0, dy = c["y1"].number() * FH - y0;
  float len2 = dx * dx + dy * dy;
  if (len2 < 1e-6f) { dx = 0; dy = 1; len2 = 1e-6f; }
  Plane m(static_cast<size_t>(W) * H);
  parallelRows(H, [&](int ya, int yb) {
    for (int y = ya; y < yb; ++y)
      for (int x = 0; x < W; ++x) {
        const float t = ((fr.x0 + x + 0.5f - x0) * dx + (fr.y0 + y + 0.5f - y0) * dy) / len2;
        m[static_cast<size_t>(y) * W + x] = 1.0f - smooth(0.0f, 1.0f, t);
      }
  });
  return m;
}

Plane renderRadial(const Json& c, const Image& img, const Frame& fr) {
  const int W = img.width(), H = img.height();
  const float L = static_cast<float>(std::max(fr.fullW, fr.fullH));
  const float cx = c["cx"].number() * fr.fullW, cy = c["cy"].number() * fr.fullH;
  const float rx = c["rx"].number() * L, ry = c["ry"].number() * L;
  const float a = static_cast<float>(c["angle"].number() * M_PI / 180.0), ca = std::cos(a), sa = std::sin(a);
  const float inner = 1.0f - static_cast<float>(c["feather"].number()) / 100.0f;
  Plane m(static_cast<size_t>(W) * H);
  parallelRows(H, [&](int ya, int yb) {
    for (int y = ya; y < yb; ++y)
      for (int x = 0; x < W; ++x) {
        const float u = fr.x0 + x + 0.5f - cx, v = fr.y0 + y + 0.5f - cy;
        const float ur = (u * ca + v * sa) / rx, vr = (-u * sa + v * ca) / ry;
        const float d = std::sqrt(ur * ur + vr * vr);
        m[static_cast<size_t>(y) * W + x] = 1.0f - smooth(inner, 1.0f, d);
      }
  });
  return m;
}

Plane renderBrush(const Json& c, const Image& img, const Frame& fr) {
  const int W = img.width(), H = img.height();
  const float L = static_cast<float>(std::max(fr.fullW, fr.fullH));
  Plane m(static_cast<size_t>(W) * H, 0.0f);
  double budget = 3e9;  // total pixels touched across all stamps (hostile-input guard)
  for (const Json& s : c["strokes"].items()) {
    const float R = std::max(1.0f, static_cast<float>(s["radius"].number()) * L);
    const float hard = static_cast<float>(s["hardness"].number()), flow = static_cast<float>(s["flow"].number());
    const bool erase = s["erase"].boolean();
    const float spacing = std::max(1.0f, R * 0.2f);
    auto stamp = [&](float px, float py) {  // px, py in full-image pixels
      const int xa = std::max(0, static_cast<int>(std::floor(px - R)) - fr.x0), xb = std::min(W - 1, static_cast<int>(std::ceil(px + R)) - fr.x0);
      const int ya = std::max(0, static_cast<int>(std::floor(py - R)) - fr.y0), yb = std::min(H - 1, static_cast<int>(std::ceil(py + R)) - fr.y0);
      if (xa > xb || ya > yb) return;
      budget -= static_cast<double>(xb - xa + 1) * (yb - ya + 1);
      for (int y = ya; y <= yb; ++y)
        for (int x = xa; x <= xb; ++x) {
          const float d = std::hypot(fr.x0 + x + 0.5f - px, fr.y0 + y + 0.5f - py) / R;
          if (d >= 1.0f) continue;
          const float f = flow * (1.0f - smooth(hard, 1.0f, d));
          float& v = m[static_cast<size_t>(y) * W + x];
          v = erase ? v * (1.0f - f) : v + (1.0f - v) * f;
        }
    };
    const auto& pts = s["points"].items();
    for (size_t i = 0; i < pts.size() && budget > 0; ++i) {
      const float x1 = static_cast<float>(pts[i].items()[0].number()) * fr.fullW, y1 = static_cast<float>(pts[i].items()[1].number()) * fr.fullH;
      if (i == 0) { stamp(x1, y1); continue; }
      const float x0 = static_cast<float>(pts[i - 1].items()[0].number()) * fr.fullW, y0 = static_cast<float>(pts[i - 1].items()[1].number()) * fr.fullH;
      const float len = std::hypot(x1 - x0, y1 - y0);
      const int steps = std::max(1, static_cast<int>(std::ceil(len / spacing)));
      for (int k = 1; k <= steps && budget > 0; ++k) stamp(x0 + (x1 - x0) * k / steps, y0 + (y1 - y0) * k / steps);
    }
  }
  return m;
}

Plane renderLuminance(const Json& c, const Image& img, const Frame&) {
  const int W = img.width(), H = img.height();
  const float lo = static_cast<float>(c["min"].number()), hi = static_cast<float>(c["max"].number()),
              fe = static_cast<float>(c["feather"].number());
  Plane m(static_cast<size_t>(W) * H);
  parallelRows(H, [&](int ya, int yb) {
    for (int y = ya; y < yb; ++y) {
      const float* p = img.row<float>(y);
      for (int x = 0; x < W; ++x, p += 4) {
        const float L = kLumaR * linearToSrgb(p[0]) + kLumaG * linearToSrgb(p[1]) + kLumaB * linearToSrgb(p[2]);
        m[static_cast<size_t>(y) * W + x] = smooth(lo - fe, lo, L) * (1.0f - smooth(hi, hi + fe, L));
      }
    }
  });
  return m;
}

Plane renderColor(const Json& c, const Image& img, const Frame&) {
  const int W = img.width(), H = img.height();
  const float hue = static_cast<float>(c["hue"].number()), range = static_cast<float>(c["range"].number());
  const float minSat = static_cast<float>(c["minSat"].number());
  const float soft = range * static_cast<float>(c["feather"].number()) / 100.0f;
  Plane m(static_cast<size_t>(W) * H);
  parallelRows(H, [&](int ya, int yb) {
    for (int y = ya; y < yb; ++y) {
      const float* p = img.row<float>(y);
      for (int x = 0; x < W; ++x, p += 4) {
        const float r = std::clamp(linearToSrgb(p[0]), 0.0f, 1.0f), g = std::clamp(linearToSrgb(p[1]), 0.0f, 1.0f),
                    b = std::clamp(linearToSrgb(p[2]), 0.0f, 1.0f);
        const float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
        float cov = 0;
        const float sat = mx > 1e-5f ? d / mx : 0.0f;
        if (d > 1e-6f && sat >= minSat * 0.5f) {
          float h = mx == r ? std::fmod((g - b) / d + 6.0f, 6.0f) : (mx == g ? (b - r) / d + 2.0f : (r - g) / d + 4.0f);
          h *= 60.0f;
          float dist = std::fabs(h - hue);
          dist = std::min(dist, 360.0f - dist);
          cov = (1.0f - smooth(range - soft, range, dist)) * smooth(minSat * 0.5f, std::max(minSat, minSat * 0.5f + 1e-3f), sat);
        }
        m[static_cast<size_t>(y) * W + x] = cov;
      }
    }
  });
  return m;
}

}  // namespace

Result<Json> normalizeMask(const Json& components) {
  if (components.isNull()) return Json::array();
  if (!components.isArray()) return makeError(ErrorCode::InvalidArgument, "mask must be an array of components");
  if (static_cast<int>(components.items().size()) > kMaxMaskComponents)
    return makeError(ErrorCode::InvalidArgument, "too many mask components");
  Json out = Json::array();
  for (const Json& c : components.items()) {
    auto n = normalizeComponent(c);
    if (!n) return n.error();
    out.push(n.take());
  }
  return out;
}

Result<std::vector<float>> renderMask(const Json& mask, const Image& img, const Frame& frame) {
  const Frame fr = resolveFrame(frame, img);
  if (img.format() != PixelFormat::RGBA32F || img.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "mask rendering requires linear RGBA32F input");
  const size_t n = static_cast<size_t>(img.width()) * img.height();
  if (mask.items().empty()) return Plane(n, 1.0f);

  Plane acc;
  bool first = true;
  for (const Json& c : mask.items()) {
    const std::string type = c["type"].string();
    Plane m = type == "linear" ? renderLinear(c, img, fr)
            : type == "radial" ? renderRadial(c, img, fr)
            : type == "brush" ? renderBrush(c, img, fr)
            : type == "luminance" ? renderLuminance(c, img, fr)
            : type == "color" ? renderColor(c, img, fr)
            : Plane();
    if (m.size() != n) return makeError(ErrorCode::InvalidArgument, "unknown mask type '" + type + "'");
    if (c["invert"].boolean()) for (float& v : m) v = 1.0f - v;
    if (first) { acc = std::move(m); first = false; continue; }
    const std::string mode = c["mode"].string("add");
    for (size_t i = 0; i < n; ++i) {
      if (mode == "subtract") acc[i] *= 1.0f - m[i];
      else if (mode == "intersect") acc[i] *= m[i];
      else acc[i] = 1.0f - (1.0f - acc[i]) * (1.0f - m[i]);  // screen: soft union
    }
  }
  return acc;
}

}  // namespace lightspot
