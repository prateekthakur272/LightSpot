// Detail, HSL and local-adjustment operations.
//
//   hsl        <band>Hue|Sat|Lum for red, orange, yellow, green, aqua, blue, purple, magenta  [-100,100]
//   sharpen    amount [0,150], radius [0.3,5] (px at 1000 px long edge), threshold [0,100]
//   clarity    amount [-100,100]
//   denoise    luminance, color [0,100]
//   vignette   amount [-100,100], midpoint, feather [0,100], roundness [-100,100]
//   grain      amount [0,100], size [0,100], seed [0,9999]
//   raw-develop (RAW sources only) whiteBalance asShot|custom, temperature [2000,25000], tint [-150,150],
//              exposure [-5,5] EV, highlights clip|keep, baselineExposure bool
//   local      mask: [component...] (see masking/mask.h), invert, amount [0,100] (default 100),
//              operations: [{type, parameters}...] - any non-geometry operation
#include "base/parallel.h"
#include "filters/detail.h"
#include "filters/hsl.h"
#include "graph/op_helpers.h"
#include "masking/mask.h"
#include "raw/raw_develop.h"

namespace lightspot::ops {

namespace {

constexpr int kMaxLocalOps = 16;

#define BAND(c) {#c "Hue", 0, -100, 100}, {#c "Sat", 0, -100, 100}, {#c "Lum", 0, -100, 100}
constexpr Spec kHsl[] = {BAND(red), BAND(orange), BAND(yellow), BAND(green), BAND(aqua), BAND(blue), BAND(purple), BAND(magenta)};
#undef BAND
constexpr Spec kSharpen[] = {{"amount", 0, 0, 150}, {"radius", 1, 0.3, 5}, {"threshold", 0, 0, 100}};
constexpr Spec kClarity[] = {{"amount", 0, -100, 100}};
constexpr Spec kDenoise[] = {{"luminance", 0, 0, 100}, {"color", 0, 0, 100}};
constexpr Spec kVignette[] = {{"amount", 0, -100, 100}, {"midpoint", 50, 0, 100}, {"feather", 50, 0, 100}, {"roundness", 0, -100, 100}};
constexpr Spec kGrain[] = {{"amount", 0, 0, 100}, {"size", 25, 0, 100}, {"seed", 0, 0, 9999}};

SharpenParams sharpenOf(const Json& n) {
  return {float(n["amount"].number()), float(n["radius"].number()), float(n["threshold"].number())};
}

bool isGeometryOrLocal(const std::string& t) {
  return isImageSpecificOp(t);
}

Result<Json> normalizeLocal(const Json& p) {
  auto base = checkObject(p);
  if (!base) return base;
  Json out = base.take();
  auto mask = normalizeMask(p["mask"]);
  if (!mask) return mask.error();
  out.set("mask", mask.take());
  out.set("invert", p["invert"].boolean(false)).set("amount", num(p, "amount", 100, 0, 100));

  Json nested = Json::array();
  if (!p["operations"].isNull() && !p["operations"].isArray())
    return makeError(ErrorCode::InvalidArgument, "operations must be an array");
  if (static_cast<int>(p["operations"].items().size()) > kMaxLocalOps)
    return makeError(ErrorCode::InvalidArgument, "too many nested operations");
  for (const Json& o : p["operations"].items()) {
    const std::string type = o["type"].string();
    if (isGeometryOrLocal(type))
      return makeError(ErrorCode::InvalidArgument, "'" + type + "' cannot be used inside a local adjustment");
    const OperationDef* def = OperationRegistry::builtin().find(type);
    if (!def) return makeError(ErrorCode::InvalidArgument, "unknown nested operation '" + type + "'");
    if (!def->tileable) return makeError(ErrorCode::InvalidArgument, "'" + type + "' needs the whole image and cannot be used inside a local adjustment");
    auto n = def->normalize(o["parameters"]);
    if (!n) return n.error();
    if (def->isIdentity(n.value())) continue;
    Json e = Json::object();
    e.set("type", type).set("parameters", n.take());
    nested.push(std::move(e));
  }
  out.set("operations", std::move(nested));
  return out;
}

// The planes of the nested operations, in order: nested operation k starts at the sum of the earlier ones' counts.
std::vector<PlaneRequest> localPlanes(const Json& n, int W, int H) {
  std::vector<PlaneRequest> all;
  for (const Json& o : n["operations"].items()) {
    const OperationDef* def = OperationRegistry::builtin().find(o["type"].string());
    if (def && def->planes)
      for (PlaneRequest& r : def->planes(o["parameters"], W, H)) all.push_back(r);
  }
  return all;
}

Result<ImagePtr> applyLocal(const ImagePtr& in, const Json& n, const Frame& frame) {
  ImagePtr adjusted = in;
  const Frame resolved = resolveFrame(frame, *in);
  int planeBase = resolved.planeBase;
  for (const Json& o : n["operations"].items()) {
    const OperationDef* def = OperationRegistry::builtin().find(o["type"].string());
    Frame nested = resolved;
    nested.planeBase = planeBase;
    if (def->planes) planeBase += static_cast<int>(def->planes(o["parameters"], resolved.fullW, resolved.fullH).size());
    auto r = def->apply(adjusted, o["parameters"], nested);
    if (!r) return r.error();
    adjusted = r.take();
  }
  if (adjusted->width() != in->width() || adjusted->height() != in->height())
    return makeError(ErrorCode::Internal, "local adjustment changed image size");
  auto mask = renderMask(n["mask"], *in, frame);
  if (!mask) return mask.error();
  auto outR = Image::create(in->width(), in->height(), in->format(), in->colorSpace(), in->alphaMode());
  if (!outR) return outR.error();
  MutableImagePtr out = outR.take();
  out->setOrientation(in->orientation());
  const float amount = static_cast<float>(n["amount"].number() / 100.0);
  const bool invert = n["invert"].boolean();
  const std::vector<float>& m = mask.value();
  parallelRows(in->height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      const float* a = in->row<float>(y);
      const float* b = adjusted->row<float>(y);
      float* d = out->row<float>(y);
      for (int x = 0; x < in->width(); ++x, a += 4, b += 4, d += 4) {
        float cov = m[static_cast<size_t>(y) * in->width() + x];
        if (invert) cov = 1.0f - cov;
        const float t = cov * amount;
        d[0] = a[0] + (b[0] - a[0]) * t;
        d[1] = a[1] + (b[1] - a[1]) * t;
        d[2] = a[2] + (b[2] - a[2]) * t;
        d[3] = a[3];
      }
    }
  });
  return ImagePtr(out);
}

}  // namespace

void registerDetailAndLocalOps(OperationRegistry& r) {
  r.add({"hsl", 1, true, [](const Json& p) { return norm(p, kHsl); }, [](const Json& n) { return isDef(n, kHsl); },
         [](const ImagePtr& in, const Json& n, const Frame&) {
           HslParams hp;
           for (int i = 0; i < kHslBands; ++i) {
             hp[i].hue = float(n[kHsl[i * 3].name].number());
             hp[i].sat = float(n[kHsl[i * 3 + 1].name].number());
             hp[i].lum = float(n[kHsl[i * 3 + 2].name].number());
           }
           return wrap(applyHsl(*in, hp));
         }});

  r.add({"sharpen", 1, true, [](const Json& p) { return norm(p, kSharpen); }, [](const Json& n) { return n["amount"].number() == 0; },
         [](const ImagePtr& in, const Json& n, const Frame& f) {
           return wrap(applySharpen(*in, sharpenOf(n), f));
         },
         [](const Json& n, int W, int H) { return sharpenHalo(sharpenOf(n), W, H); }});

  {
    OperationDef d{"clarity", 1, true, [](const Json& p) { return norm(p, kClarity); }, [](const Json& n) { return isDef(n, kClarity); },
                   [](const ImagePtr& in, const Json& n, const Frame& f) { return wrap(applyClarity(*in, float(n["amount"].number()), f)); },
                   [](const Json&, int W, int H) { return clarityHalo(W, H); }};
    d.planes = [](const Json&, int W, int H) { return clarityPlanes(W, H); };
    r.add(std::move(d));
  }

  r.add({"denoise", 1, true, [](const Json& p) { return norm(p, kDenoise); }, [](const Json& n) { return isDef(n, kDenoise); },
         [](const ImagePtr& in, const Json& n, const Frame& f) {
           return wrap(applyDenoise(*in, float(n["luminance"].number()), float(n["color"].number()), f));
         },
         [](const Json& n, int W, int H) { return denoiseHalo(float(n["luminance"].number()), float(n["color"].number()), W, H); }});

  r.add({"vignette", 1, true, [](const Json& p) { return norm(p, kVignette); }, [](const Json& n) { return n["amount"].number() == 0; },
         [](const ImagePtr& in, const Json& n, const Frame& f) {
           return wrap(applyVignette(*in, {float(n["amount"].number()), float(n["midpoint"].number()),
                                           float(n["feather"].number()), float(n["roundness"].number())}, f));
         }});

  r.add({"grain", 1, true, [](const Json& p) { return norm(p, kGrain); }, [](const Json& n) { return n["amount"].number() == 0; },
         [](const ImagePtr& in, const Json& n, const Frame& f) {
           return wrap(applyGrain(*in, {float(n["amount"].number()), float(n["size"].number()), int(n["seed"].number())}, f));
         }});

  // RAW development settings. A source operation: it parametrizes how a RAW source is read
  // (see ImageSource), so it never runs as a pixel stage and is ignored for raster images.
  {
    OperationDef d{"raw-develop", 1, true, normalizeDevelopParams, [](const Json&) { return true; },
                   [](const ImagePtr&, const Json&, const Frame&) -> Result<ImagePtr> {
                     return makeError(ErrorCode::Internal, "raw-develop is a source operation");
                   }};
    d.sourceOp = true;
    r.add(std::move(d));
  }

  {
    OperationDef d{"local", 1, true, normalizeLocal,
                   [](const Json& n) { return n["operations"].items().empty() || n["amount"].number() == 0; }, applyLocal,
                   // The nested chain runs on the tile, so its halos add up.
                   [](const Json& n, int W, int H) {
                     int halo = 0;
                     for (const Json& o : n["operations"].items()) {
                       const OperationDef* def = OperationRegistry::builtin().find(o["type"].string());
                       if (def->halo) halo += def->halo(o["parameters"], W, H);
                     }
                     return halo;
                   }};
    d.planes = localPlanes;
    r.add(std::move(d));
  }
}

}  // namespace lightspot::ops
