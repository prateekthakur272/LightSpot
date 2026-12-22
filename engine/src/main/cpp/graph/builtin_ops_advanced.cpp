// Advanced restoration and retouching. Parameter reference (ranges are clamped; defaults in brackets):
//
//   denoise-nlm   luminance [0,100] (0), detail [0,100] (50), color [0,100] (0), search [1,5] (3)
//                 non-local-means noise reduction; keeps edges and texture much better than the plain "denoise"
//   deblur        amount [0,100] (0), radius [0.3,3] (1), iterations [1,12] (8), noise [0,100] (30)
//                 Richardson-Lucy deconvolution of a Gaussian blur
//   soften-skin   amount [0,100] (0), radius [1,100] (30), smoothness [0,100] (50), keepDetail [0,100] (20),
//                 skinOnly [0,100] (100), tolerance [0,100] (50)
//   red-eye       spots: [{x, y, radius}] (normalized, radius = fraction of the long edge), sensitivity [0,100] (50), darken [0,100] (40)
#include "filters/advanced.h"
#include "graph/op_helpers.h"

namespace lightspot::ops {

namespace {

constexpr Spec kNlm[] = {{"luminance", 0, 0, 100}, {"detail", 50, 0, 100}, {"color", 0, 0, 100}, {"search", 3, 1, 5}};
constexpr Spec kDeblur[] = {{"amount", 0, 0, 100}, {"radius", 1.0, 0.3, 3.0}, {"iterations", 8, 1, 12}, {"noise", 30, 0, 100}};
constexpr Spec kSkin[] = {{"amount", 0, 0, 100}, {"radius", 30, 1, 100}, {"smoothness", 50, 0, 100}, {"keepDetail", 20, 0, 100},
                          {"skinOnly", 100, 0, 100}, {"tolerance", 50, 0, 100}};
constexpr Spec kRedEyeNum[] = {{"sensitivity", 50, 0, 100}, {"darken", 40, 0, 100}};
constexpr int kMaxRedEyeSpots = 64;

float f(const Json& n, const char* k) { return static_cast<float>(n[k].number()); }

NlmParams nlmOf(const Json& n) { return {f(n, "luminance"), f(n, "detail"), f(n, "color"), int(std::lround(n["search"].number()))}; }
DeblurParams deblurOf(const Json& n) { return {f(n, "amount"), f(n, "radius"), int(std::lround(n["iterations"].number())), f(n, "noise")}; }
SoftenSkinParams skinOf(const Json& n) {
  return {f(n, "amount"), f(n, "radius"), f(n, "smoothness"), f(n, "keepDetail"), f(n, "skinOnly"), f(n, "tolerance")};
}
RedEyeParams redEyeOf(const Json& n) {
  RedEyeParams p;
  p.sensitivity = f(n, "sensitivity"); p.darken = f(n, "darken");
  for (const Json& s : n["spots"].items()) p.spots.push_back({f(s, "x"), f(s, "y"), f(s, "radius")});
  return p;
}

}  // namespace

void registerAdvancedOps(OperationRegistry& r) {
  {
    OperationDef d;
    d.type = "denoise-nlm"; d.tileable = true;
    d.normalize = [](const Json& p) -> Result<Json> {
      auto out = norm(p, kNlm);
      if (!out) return out;
      Json o = out.take();
      o.set("search", std::round(o["search"].number()));
      return o;
    };
    d.isIdentity = [](const Json& n) { return n["luminance"].number() == 0 && n["color"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyNlmDenoise(*in, nlmOf(n), fr)); };
    d.halo = [](const Json& n, int, int) { return nlmHalo(nlmOf(n)); };
    d.scratchBytesPerPixel = 125;   // measured: about 118 B/px of temporary planes and allocator overhead
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "deblur"; d.tileable = true;
    d.normalize = [](const Json& p) -> Result<Json> {
      auto out = norm(p, kDeblur);
      if (!out) return out;
      Json o = out.take();
      o.set("iterations", std::round(o["iterations"].number()));
      return o;
    };
    d.isIdentity = [](const Json& n) { return n["amount"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyDeblur(*in, deblurOf(n), fr)); };
    d.halo = [](const Json& n, int W, int H) { return deblurHalo(deblurOf(n), W, H); };
    d.scratchBytesPerPixel = 105;   // measured: about 100 B/px (planes plus the blur's own scratch)
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "soften-skin"; d.tileable = true;
    d.normalize = [](const Json& p) { return norm(p, kSkin); };
    d.isIdentity = [](const Json& n) { return n["amount"].number() == 0; };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applySoftenSkin(*in, skinOf(n), fr)); };
    d.halo = [](const Json& n, int W, int H) { return softenSkinHalo(skinOf(n), W, H); };
    d.scratchBytesPerPixel = 225;   // measured: about 215 B/px (the guided filter keeps ~23 float planes alive)
    r.add(std::move(d));
  }
  {
    OperationDef d;
    d.type = "red-eye"; d.tileable = true;
    d.normalize = [](const Json& p) -> Result<Json> {
      auto base = norm(p, kRedEyeNum);
      if (!base) return base;
      if (!p["spots"].isNull() && !p["spots"].isArray()) return makeError(ErrorCode::InvalidArgument, "spots must be an array");
      if (static_cast<int>(p["spots"].items().size()) > kMaxRedEyeSpots) return makeError(ErrorCode::InvalidArgument, "too many red-eye spots");
      Json out = base.take(), spots = Json::array();
      for (const Json& s : p["spots"].items()) {
        Json o = Json::object();
        o.set("x", num(s, "x", 0.5, 0, 1)).set("y", num(s, "y", 0.5, 0, 1)).set("radius", num(s, "radius", 0.02, 0.002, 0.2));
        spots.push(std::move(o));
      }
      out.set("spots", std::move(spots));
      return out;
    };
    d.isIdentity = [](const Json& n) { return n["spots"].items().empty(); };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyRedEye(*in, redEyeOf(n), fr)); };
    r.add(std::move(d));
  }
}

}  // namespace lightspot::ops
