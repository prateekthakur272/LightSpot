// Glue between JSON parameters and the pixel/geometry functions.
//
// Parameter reference (all ranges are clamped, not rejected):
//   exposure       ev [-5,5] stops
//   white-balance  temperature [2500,25000] K (6500 neutral), tint [-150,150]
//   tone           contrast, highlights, shadows, whites, blacks  [-100,100]
//   color          saturation, vibrance [-100,100]
//   curve          master/red/green/blue: [[x,y],...] in [0,1]
//   orientation    quarterTurns (int, CW), flipH, flipV
//   crop           x, y, width, height - normalized to the current image
//   straighten     angle [-45,45] degrees, clockwise
#include <algorithm>
#include <cmath>

#include "filters/filters.h"
#include "geometry/transform.h"
#include "graph/op_helpers.h"
#include "graph/registry.h"

namespace lightspot {

using namespace ops;

namespace {

constexpr Spec kExposure[] = {{"ev", 0, -5, 5}};
constexpr Spec kWb[] = {{"temperature", 6500, 2500, 25000}, {"tint", 0, -150, 150}};
constexpr Spec kTone[] = {{"contrast", 0, -100, 100}, {"highlights", 0, -100, 100}, {"shadows", 0, -100, 100},
                          {"whites", 0, -100, 100}, {"blacks", 0, -100, 100}};
constexpr Spec kColor[] = {{"saturation", 0, -100, 100}, {"vibrance", 0, -100, 100}};
constexpr Spec kStraighten[] = {{"angle", 0, -45, 45}};

QuarterTransform quarterOf(const Json& n) {
  return {static_cast<int>(n["quarterTurns"].number()), n["flipH"].boolean(), n["flipV"].boolean()};
}

// Pixel rectangle of a normalized crop on an image of the given size.
Rect cropRectFor(const Json& n, int W, int H) {
  const int x = std::clamp(static_cast<int>(std::lround(n["x"].number() * W)), 0, W - 1);
  const int y = std::clamp(static_cast<int>(std::lround(n["y"].number() * H)), 0, H - 1);
  const int w = std::clamp(static_cast<int>(std::lround(n["width"].number() * W)), 1, W - x);
  const int h = std::clamp(static_cast<int>(std::lround(n["height"].number() * H)), 1, H - y);
  return {x, y, w, h};
}

// ---- curves

Json curveToJson(const Json& pts) {
  CurvePoints c;
  for (const Json& p : pts.items())
    if (p.isArray() && p.items().size() == 2 && p.items()[0].isNumber() && p.items()[1].isNumber() &&
        std::isfinite(p.items()[0].number()) && std::isfinite(p.items()[1].number()))
      c.push_back({static_cast<float>(std::clamp(p.items()[0].number(), 0.0, 1.0)),
                   static_cast<float>(std::clamp(p.items()[1].number(), 0.0, 1.0))});
  std::sort(c.begin(), c.end());
  c.erase(std::unique(c.begin(), c.end(), [](auto& a, auto& b) { return a[0] == b[0]; }), c.end());
  if (c.size() < 2) c.clear();  // a single point is not a curve; treat as identity
  Json out = Json::array();
  for (auto& p : c) out.push(Json::array().push(static_cast<double>(p[0])).push(static_cast<double>(p[1])));
  return out;
}

CurvePoints curveFromJson(const Json& j) {
  CurvePoints c;
  for (const Json& p : j.items()) c.push_back({static_cast<float>(p.items()[0].number()), static_cast<float>(p.items()[1].number())});
  return c;
}

bool curveIsIdentity(const Json& j) {
  if (j.items().empty()) return true;
  for (const Json& p : j.items())
    if (std::fabs(p.items()[0].number() - p.items()[1].number()) > 1e-6) return false;
  return j.items().size() >= 2;
}

}  // namespace

const OperationRegistry& OperationRegistry::builtin() {
  static const OperationRegistry reg = [] {
    OperationRegistry r;

    r.add({"exposure", 1, true,
           [](const Json& p) { return norm(p, kExposure); },
           [](const Json& n) { return isDef(n, kExposure); },
           [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyExposure(*in, float(n["ev"].number()))); }});

    r.add({"white-balance", 1, true,
           [](const Json& p) { return norm(p, kWb); },
           [](const Json& n) { return isDef(n, kWb); },
           [](const ImagePtr& in, const Json& n, const Frame&) {
             return wrap(applyWhiteBalance(*in, float(n["temperature"].number()), float(n["tint"].number())));
           }});

    r.add({"tone", 1, true,
           [](const Json& p) { return norm(p, kTone); },
           [](const Json& n) { return isDef(n, kTone); },
           [](const ImagePtr& in, const Json& n, const Frame&) {
             ToneParams t;
             t.contrast = float(n["contrast"].number()); t.highlights = float(n["highlights"].number());
             t.shadows = float(n["shadows"].number());   t.whites = float(n["whites"].number());
             t.blacks = float(n["blacks"].number());
             return wrap(applyTone(*in, t));
           }});

    r.add({"color", 1, true,
           [](const Json& p) { return norm(p, kColor); },
           [](const Json& n) { return isDef(n, kColor); },
           [](const ImagePtr& in, const Json& n, const Frame&) {
             return wrap(applyColor(*in, float(n["saturation"].number()), float(n["vibrance"].number())));
           }});

    r.add({"curve", 1, true,
           [](const Json& p) -> Result<Json> {
             auto base = checkObject(p);
             if (!base) return base;
             Json out = base.take();
             for (const char* ch : {"master", "red", "green", "blue"}) out.set(ch, curveToJson(p[ch]));
             return out;
           },
           [](const Json& n) {
             for (const char* ch : {"master", "red", "green", "blue"}) if (!curveIsIdentity(n[ch])) return false;
             return true;
           },
           [](const ImagePtr& in, const Json& n, const Frame&) {
             CurveParams cp{curveFromJson(n["master"]), curveFromJson(n["red"]), curveFromJson(n["green"]),
                            curveFromJson(n["blue"])};
             return wrap(applyCurves(*in, cp));
           }});

    {
      OperationDef d{"orientation", 1, true,
           [](const Json& p) -> Result<Json> {
             auto base = checkObject(p);
             if (!base) return base;
             Json out = base.take();
             const double q = num(p, "quarterTurns", 0, -1e6, 1e6);
             out.set("quarterTurns", ((static_cast<long long>(std::llround(q)) % 4) + 4) % 4);
             out.set("flipH", p["flipH"].boolean(false)).set("flipV", p["flipV"].boolean(false));
             return out;
           },
           [](const Json& n) { return n["quarterTurns"].number() == 0 && !n["flipH"].boolean() && !n["flipV"].boolean(); },
           [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyQuarterTransform(*in, quarterOf(n))); },
           nullptr, std::nullopt};
      d.geometry = TileGeometry{
          [](int w, int h, const Json& n, int& ow, int& oh) { quarterOutputSize(quarterOf(n), w, h, ow, oh); },
          [](const Rect& out, int w, int h, const Json& n) { return quarterInputRect(quarterOf(n), out, w, h); },
          [](const ImagePtr& in, const Rect&, const Rect&, int, int, const Json& n) {
            return wrap(applyQuarterTransform(*in, quarterOf(n)));
          }};
      r.add(std::move(d));
    }

    {
      OperationDef d{"crop", 1, true,
           [](const Json& p) -> Result<Json> {
             auto base = checkObject(p);
             if (!base) return base;
             Json out = base.take();
             const double x = num(p, "x", 0, 0, 0.999), y = num(p, "y", 0, 0, 0.999);
             out.set("x", x).set("y", y);
             out.set("width", num(p, "width", 1 - x, 0.001, 1 - x)).set("height", num(p, "height", 1 - y, 0.001, 1 - y));
             return out;
           },
           [](const Json& n) {
             return n["x"].number() == 0 && n["y"].number() == 0 && n["width"].number() == 1 && n["height"].number() == 1;
           },
           [](const ImagePtr& in, const Json& n, const Frame&) {
             const Rect c = cropRectFor(n, in->width(), in->height());
             return wrap(cropPixels(*in, c.x, c.y, c.w, c.h));
           },
           nullptr, std::nullopt};
      d.geometry = TileGeometry{
          [](int w, int h, const Json& n, int& ow, int& oh) { const Rect c = cropRectFor(n, w, h); ow = c.w; oh = c.h; },
          [](const Rect& out, int w, int h, const Json& n) {
            const Rect c = cropRectFor(n, w, h);
            return out.translated(c.x, c.y);
          },
          [](const ImagePtr& in, const Rect&, const Rect&, int, int, const Json&) -> Result<ImagePtr> { return in; }};
      r.add(std::move(d));
    }

    {
      OperationDef d{"straighten", 1, true,
           [](const Json& p) { return norm(p, kStraighten); },
           [](const Json& n) { return isDef(n, kStraighten); },
           [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(straighten(*in, float(n["angle"].number()))); },
           nullptr, std::nullopt};
      d.geometry = TileGeometry{
          [](int w, int h, const Json&, int& ow, int& oh) { ow = w; oh = h; },
          [](const Rect& out, int w, int h, const Json& n) { return straightenInputRect(out, w, h, float(n["angle"].number())); },
          [](const ImagePtr& in, const Rect& inRect, const Rect& outRect, int w, int h, const Json& n) {
            return wrap(straightenRegion(*in, inRect, outRect, w, h, float(n["angle"].number())));
          }};
      r.add(std::move(d));
    }

    ops::registerDetailAndLocalOps(r);
    ops::registerCreativeOps(r);
    ops::registerLightroomOps(r);
    ops::registerAdvancedOps(r);
    return r;
  }();
  return reg;
}

}  // namespace lightspot
