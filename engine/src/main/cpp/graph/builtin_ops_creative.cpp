// Snapseed-style tools. Parameter reference (ranges are clamped; defaults in brackets):
//
//   Tune/Details
//   brightness     amount [-100,100] (0)
//   ambiance       amount [-100,100] (0)
//   structure      amount [-100,100] (0)
//   Filters
//   black-white    filter neutral|red|orange|yellow|green|blue, contrast, brightness [-100,100], toning [0,100]
//   noir           strength 50, wash 0, grain 20, vignette 30 [0,100], seed
//   glamour-glow   glow [0,100] (0), saturation, warmth [-100,100]
//   tonal-contrast high, mid, low [-100,100]
//   hdr-scape      strength [0,100] (0), saturation [-100,100], shadows [0,100]
//   drama          amount [0,100] (0), saturation [-100,100]
//   lens-blur      mode radial|linear, cx, cy, rx, ry, angle, strength [0,100] (0 = off), transition, vignette
//   grunge         texture [0,100] (0 = off), contrast, saturation [-100,100], seed
//   grainy-film    grain, size, fade, contrast [0,100], seed
//   vintage        fade, warmth, saturation[-100,100], vignette
//   retrolux       leak, leakAngle, scratches, contrast, saturation, grain, seed
//   frame          style solid|rounded|double|polaroid, width [0,30], r, g, b [0,1]
//   Geometry / retouch (whole-image, not tiled; never part of presets or `local`)
//   perspective    vertical, horizontal [-100,100], rotate [-45,45], scale [50,150]
//   expand         left, top, right, bottom [0,1], fill smart|mirror|color, r, g, b
//   heal           spots: [{x, y, radius, sx?, sy?}] (normalized; no sx/sy = automatic source)
#include "filters/creative.h"
#include "graph/op_helpers.h"

namespace lightspot::ops {

namespace {

constexpr Spec kBrightness[] = {{"amount", 0, -100, 100}};
constexpr Spec kAmbiance[] = {{"amount", 0, -100, 100}};
constexpr Spec kStructure[] = {{"amount", 0, -100, 100}};
constexpr Spec kBw[] = {{"contrast", 0, -100, 100}, {"brightness", 0, -100, 100}, {"toning", 0, 0, 100}};
constexpr Spec kNoir[] = {{"strength", 50, 0, 100}, {"wash", 0, 0, 100}, {"grain", 20, 0, 100}, {"vignette", 30, 0, 100}, {"seed", 0, 0, 9999}};
constexpr Spec kGlow[] = {{"glow", 0, 0, 100}, {"saturation", 0, -100, 100}, {"warmth", 0, -100, 100}};
constexpr Spec kTonal[] = {{"high", 0, -100, 100}, {"mid", 0, -100, 100}, {"low", 0, -100, 100}};
constexpr Spec kHdr[] = {{"strength", 0, 0, 100}, {"saturation", 0, -100, 100}, {"shadows", 0, 0, 100}};
constexpr Spec kDrama[] = {{"amount", 0, 0, 100}, {"saturation", 0, -100, 100}};
constexpr Spec kLens[] = {{"cx", 0.5, 0, 1}, {"cy", 0.5, 0, 1}, {"rx", 0.2, 0.005, 2}, {"ry", 0.2, 0.005, 2}, {"angle", 0, -180, 180},
                          {"strength", 0, 0, 100}, {"transition", 50, 0, 100}, {"vignette", 0, 0, 100}};
constexpr Spec kGrunge[] = {{"texture", 0, 0, 100}, {"contrast", 20, -100, 100}, {"saturation", -20, -100, 100}, {"seed", 0, 0, 9999}};
constexpr Spec kGrainy[] = {{"grain", 0, 0, 100}, {"size", 30, 0, 100}, {"fade", 20, 0, 100}, {"contrast", 10, 0, 100}, {"seed", 0, 0, 9999}};
constexpr Spec kVintage[] = {{"fade", 0, 0, 100}, {"warmth", 0, -100, 100}, {"saturation", 0, -100, 100}, {"vignette", 0, 0, 100}};
constexpr Spec kRetro[] = {{"leak", 0, 0, 100}, {"leakAngle", 45, 0, 360}, {"scratches", 0, 0, 100}, {"contrast", 0, -100, 100},
                           {"saturation", 0, -100, 100}, {"grain", 0, 0, 100}, {"seed", 0, 0, 9999}};
constexpr Spec kFrame[] = {{"width", 0, 0, 30}, {"r", 1, 0, 1}, {"g", 1, 0, 1}, {"b", 1, 0, 1}};
constexpr Spec kPersp[] = {{"vertical", 0, -100, 100}, {"horizontal", 0, -100, 100}, {"rotate", 0, -45, 45}, {"scale", 100, 50, 150}};
constexpr Spec kExpand[] = {{"left", 0, 0, 1}, {"top", 0, 0, 1}, {"right", 0, 0, 1}, {"bottom", 0, 0, 1}, {"r", 0, 0, 1}, {"g", 0, 0, 1}, {"b", 0, 0, 1}};

constexpr int kMaxHealSpots = 64;

float f(const Json& n, const char* k) { return static_cast<float>(n[k].number()); }

// Normalizes the numeric spec, then an enum string field (falls back to the first choice).
template <size_t N>
Result<Json> normWithEnum(const Json& p, const Spec (&s)[N], const char* key, std::initializer_list<const char*> choices) {
  auto r = norm(p, s);
  if (!r) return r;
  Json out = r.take();
  std::string v = p[key].isString() ? p[key].string() : "";
  bool ok = false;
  for (const char* c : choices) ok = ok || v == c;
  out.set(key, ok ? v : std::string(*choices.begin()));
  return out;
}

void add(OperationRegistry& r, OperationDef d) { r.add(std::move(d)); }

template <size_t N>
OperationDef simple(const char* type, const Spec (&s)[N], bool (*identity)(const Json&),
                    std::function<Result<ImagePtr>(const ImagePtr&, const Json&, const Frame&)> apply,
                    std::function<int(const Json&, int, int)> halo = nullptr) {
  OperationDef d;
  d.type = type;
  d.tileable = true;
  d.normalize = [&s](const Json& p) { return norm(p, s); };
  d.isIdentity = identity;
  d.apply = std::move(apply);
  d.halo = std::move(halo);
  return d;
}

std::vector<HealSpot> spotsOf(const Json& n) {
  std::vector<HealSpot> v;
  for (const Json& s : n["spots"].items()) {
    HealSpot h;
    h.x = f(s, "x"); h.y = f(s, "y"); h.radius = f(s, "radius");
    h.autoSource = s["auto"].boolean(true);
    h.sx = f(s, "sx"); h.sy = f(s, "sy");
    v.push_back(h);
  }
  return v;
}

LensBlurParams lensOf(const Json& n) {
  LensBlurParams p;
  p.linear = n["mode"].string() == "linear";
  p.cx = f(n, "cx"); p.cy = f(n, "cy"); p.rx = f(n, "rx"); p.ry = f(n, "ry"); p.angle = f(n, "angle");
  p.strength = f(n, "strength"); p.transition = f(n, "transition"); p.vignette = f(n, "vignette");
  return p;
}

ExpandParams expandOf(const Json& n) {
  ExpandParams p;
  p.left = f(n, "left"); p.top = f(n, "top"); p.right = f(n, "right"); p.bottom = f(n, "bottom");
  p.fill = n["fill"].string(); p.r = f(n, "r"); p.g = f(n, "g"); p.b = f(n, "b");
  return p;
}

}  // namespace

void registerCreativeOps(OperationRegistry& r) {
  add(r, simple("brightness", kBrightness, [](const Json& n) { return isDef(n, kBrightness); },
                [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyBrightness(*in, f(n, "amount"))); }));

  add(r, simple("ambiance", kAmbiance, [](const Json& n) { return isDef(n, kAmbiance); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyAmbiance(*in, f(n, "amount"), fr)); },
                [](const Json&, int W, int H) { return ambianceHalo(W, H); }));

  add(r, simple("structure", kStructure, [](const Json& n) { return isDef(n, kStructure); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyStructure(*in, f(n, "amount"), fr)); },
                [](const Json&, int W, int H) { return structureHalo(W, H); }));

  {
    OperationDef d = simple("black-white", kBw, [](const Json&) { return false; },
        [](const ImagePtr& in, const Json& n, const Frame&) {
          return wrap(applyBlackWhite(*in, {n["filter"].string(), f(n, "contrast"), f(n, "brightness"), f(n, "toning")}));
        });
    d.normalize = [](const Json& p) { return normWithEnum(p, kBw, "filter", {"neutral", "red", "orange", "yellow", "green", "blue"}); };
    add(r, std::move(d));
  }

  add(r, simple("noir", kNoir, [](const Json&) { return false; },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyNoir(*in, {f(n, "strength"), f(n, "wash"), f(n, "grain"), f(n, "vignette"), int(n["seed"].number())}, fr));
                }));

  add(r, simple("glamour-glow", kGlow, [](const Json& n) { return isDef(n, kGlow); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyGlamourGlow(*in, {f(n, "glow"), f(n, "saturation"), f(n, "warmth")}, fr));
                },
                [](const Json&, int W, int H) { return glamourHalo(W, H); }));

  add(r, simple("tonal-contrast", kTonal, [](const Json& n) { return isDef(n, kTonal); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyTonalContrast(*in, {f(n, "high"), f(n, "mid"), f(n, "low")}, fr));
                },
                [](const Json&, int W, int H) { return tonalContrastHalo(W, H); }));

  add(r, simple("hdr-scape", kHdr, [](const Json& n) { return isDef(n, kHdr); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyHdrScape(*in, {f(n, "strength"), f(n, "saturation"), f(n, "shadows")}, fr));
                },
                [](const Json&, int W, int H) { return hdrHalo(W, H); }));

  add(r, simple("drama", kDrama, [](const Json& n) { return isDef(n, kDrama); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyDrama(*in, {f(n, "amount"), f(n, "saturation")}, fr));
                },
                [](const Json&, int W, int H) { return dramaHalo(W, H); }));

  {
    OperationDef d = simple("lens-blur", kLens, [](const Json& n) { return n["strength"].number() == 0; },
        [](const ImagePtr& in, const Json& n, const Frame& fr) { return wrap(applyLensBlur(*in, lensOf(n), fr)); },
        [](const Json& n, int W, int H) { return lensBlurHalo(lensOf(n), W, H); });
    d.normalize = [](const Json& p) { return normWithEnum(p, kLens, "mode", {"radial", "linear"}); };
    add(r, std::move(d));
  }

  add(r, simple("grunge", kGrunge, [](const Json& n) { return n["texture"].number() == 0; },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyGrunge(*in, {f(n, "texture"), f(n, "contrast"), f(n, "saturation"), int(n["seed"].number())}, fr));
                }));

  add(r, simple("grainy-film", kGrainy, [](const Json&) { return false; },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyGrainyFilm(*in, {f(n, "grain"), f(n, "size"), f(n, "fade"), f(n, "contrast"), int(n["seed"].number())}, fr));
                }));

  add(r, simple("vintage", kVintage, [](const Json& n) { return isDef(n, kVintage); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyVintage(*in, {f(n, "fade"), f(n, "warmth"), f(n, "saturation"), f(n, "vignette")}, fr));
                }));

  add(r, simple("retrolux", kRetro, [](const Json& n) { return isDef(n, kRetro); },
                [](const ImagePtr& in, const Json& n, const Frame& fr) {
                  return wrap(applyRetrolux(*in, {f(n, "leak"), f(n, "leakAngle"), f(n, "scratches"), f(n, "contrast"), f(n, "saturation"),
                                                  f(n, "grain"), int(n["seed"].number())}, fr));
                }));

  {
    OperationDef d = simple("frame", kFrame, [](const Json& n) { return n["width"].number() == 0; },
        [](const ImagePtr& in, const Json& n, const Frame& fr) {
          return wrap(applyFrame(*in, {n["style"].string(), f(n, "width"), f(n, "r"), f(n, "g"), f(n, "b")}, fr));
        });
    d.normalize = [](const Json& p) { return normWithEnum(p, kFrame, "style", {"solid", "rounded", "double", "polaroid"}); };
    add(r, std::move(d));
  }

  // ---- whole-image operations (tileable = false: the exporter renders the whole image)
  {
    OperationDef d = simple("perspective", kPersp, [](const Json& n) { return isDef(n, kPersp); },
        [](const ImagePtr& in, const Json& n, const Frame&) {
          return wrap(applyPerspective(*in, f(n, "vertical"), f(n, "horizontal"), f(n, "rotate"), f(n, "scale")));
        });
    d.tileable = false;
    add(r, std::move(d));
  }
  {
    OperationDef d = simple("expand", kExpand, [](const Json& n) {
          return n["left"].number() == 0 && n["top"].number() == 0 && n["right"].number() == 0 && n["bottom"].number() == 0; },
        [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyExpand(*in, expandOf(n))); });
    d.tileable = false;
    d.normalize = [](const Json& p) { return normWithEnum(p, kExpand, "fill", {"smart", "mirror", "color"}); };
    add(r, std::move(d));
  }
  {
    OperationDef d;
    d.type = "heal";
    d.tileable = false;
    d.normalize = [](const Json& p) -> Result<Json> {
      auto base = checkObject(p);
      if (!base) return base;
      if (!p["spots"].isNull() && !p["spots"].isArray()) return makeError(ErrorCode::InvalidArgument, "spots must be an array");
      if (static_cast<int>(p["spots"].items().size()) > kMaxHealSpots) return makeError(ErrorCode::InvalidArgument, "too many heal spots");
      Json out = base.take(), spots = Json::array();
      for (const Json& s : p["spots"].items()) {
        Json o = Json::object();
        o.set("x", num(s, "x", 0.5, 0, 1)).set("y", num(s, "y", 0.5, 0, 1)).set("radius", num(s, "radius", 0.02, 0.002, 0.2));
        // An explicit "auto" wins (that is how a normalized spot looks); otherwise sx/sy select a manual source.
        const bool manual = s["auto"].isBool() ? !s["auto"].boolean() : (s["sx"].isNumber() && s["sy"].isNumber());
        o.set("auto", !manual);
        o.set("sx", manual ? num(s, "sx", 0.5, 0, 1) : 0.0).set("sy", manual ? num(s, "sy", 0.5, 0, 1) : 0.0);
        spots.push(std::move(o));
      }
      out.set("spots", std::move(spots));
      return out;
    };
    d.isIdentity = [](const Json& n) { return n["spots"].items().empty(); };
    d.apply = [](const ImagePtr& in, const Json& n, const Frame&) { return wrap(applyHeal(*in, spotsOf(n))); };
    add(r, std::move(d));
  }
}

}  // namespace lightspot::ops
