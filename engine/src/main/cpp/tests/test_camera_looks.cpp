#include <cmath>
#include <map>
#include <set>

#include "graph/camera_looks.h"
#include "graph/catalogue.h"
#include "graph/looks.h"
#include "graph/renderer.h"
#include "image-io/row_sink.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

namespace {

const Preset* findLook(const std::string& brand, const std::string& name) {
  for (const Preset& p : builtinLooks()) if (p.brand == brand && p.name == name) return &p;
  return nullptr;
}

// A palette of saturated colours, skin tones, greys and sky/foliage: something every look has to cope with.
ImagePtr palette() {
  static const float cols[][3] = {{0.80f, 0.10f, 0.08f}, {0.08f, 0.55f, 0.12f}, {0.10f, 0.20f, 0.80f}, {0.85f, 0.75f, 0.10f}, {0.30f, 0.60f, 0.70f},
                                  {0.55f, 0.30f, 0.22f}, {0.80f, 0.55f, 0.45f}, {0.18f, 0.18f, 0.18f}, {0.50f, 0.50f, 0.50f}, {0.85f, 0.85f, 0.85f},
                                  {0.40f, 0.25f, 0.55f}, {0.25f, 0.45f, 0.20f}};
  return makeWorking(240, 160, [](int x, int y, float* p) {
    const int i = (x / 40) + 6 * (y / 80);
    for (int c = 0; c < 3; ++c) p[c] = cols[i % 12][c];
  });
}

ImagePtr renderLook(const Preset& look, const ImagePtr& src, float amount = 1.0f) {
  Renderer r(0);
  auto doc = applyPreset(EditDocument{}, look, amount);
  EXPECT(doc.ok());
  RenderOptions ro; ro.useCache = false;
  auto out = r.render(src, doc.value(), ro);
  EXPECT(out.ok());
  return out.ok() ? out.value().image : src;
}

double meanSaturation(const Image& img) {   // HSV saturation of the encoded colours
  double s = 0; int n = 0;
  for (int y = 0; y < img.height(); y += 3) for (int x = 0; x < img.width(); x += 3) {
    const float* p = px(img, x, y);
    const float e[3] = {linearToSrgb(p[0]), linearToSrgb(p[1]), linearToSrgb(p[2])};
    const float mx = std::max({e[0], e[1], e[2]}), mn = std::min({e[0], e[1], e[2]});
    s += mx > 1e-4f ? (mx - mn) / mx : 0.0f; ++n;
  }
  return s / n;
}

double hueOf(const float* lin) {
  const float e[3] = {linearToSrgb(lin[0]), linearToSrgb(lin[1]), linearToSrgb(lin[2])};
  const float mx = std::max({e[0], e[1], e[2]}), mn = std::min({e[0], e[1], e[2]});
  if (mx - mn < 1e-5f) return 0;
  double h;
  if (mx == e[0]) h = std::fmod((e[1] - e[2]) / (mx - mn), 6.0f);
  else if (mx == e[1]) h = (e[2] - e[0]) / (mx - mn) + 2.0f;
  else h = (e[0] - e[1]) / (mx - mn) + 4.0f;
  h *= 60.0;
  return h < 0 ? h + 360.0 : h;
}
double hueDistance(double a, double b) { double d = std::fabs(a - b); return d > 180 ? 360 - d : d; }

double meanAbsDiff(const Image& a, const Image& b) {
  double s = 0;
  for (int y = 0; y < a.height(); ++y) for (int x = 0; x < a.width() * 4; ++x) s += std::fabs(a.row<float>(y)[x] - b.row<float>(y)[x]);
  return s / (double(a.width()) * a.height() * 4);
}

bool hasToning(const Preset& p) {
  for (const Operation& o : p.operations) if (o.type == "black-white" && o.params["toning"].number() > 0) return true;
  return false;
}

}  // namespace

TEST(camera_looks_cover_the_popular_brands_and_are_well_formed) {
  std::map<std::string, int> perBrand;
  std::set<std::pair<std::string, std::string>> seen;
  int camera = 0;
  for (const Preset& p : builtinLooks()) {
    EXPECT(!p.brand.empty());
    EXPECT(!p.name.empty());
    EXPECT(seen.insert({p.brand, p.name}).second);   // brand + name identifies a look
    if (p.brand == "LightSpot") continue;
    ++camera; ++perBrand[p.brand];
    EXPECT(!p.description.empty());
    EXPECT(!p.operations.empty());
    std::set<std::string> types;
    for (const Operation& o : p.operations) {
      const OperationDef* def = OperationRegistry::builtin().find(o.type);
      EXPECT(def != nullptr);                          // only operations the engine has
      EXPECT(!isImageSpecificOp(o.type));
      EXPECT(types.insert(o.type).second);             // one of each type: a preset merges by type
    }
  }
  EXPECT(camera >= 80);
  EXPECT_EQ(size_t(camera), kCameraLookCount);
  for (auto [brand, minimum] : {std::pair<const char*, int>{"Kodak", 12}, {"Fujifilm", 12}, {"Nikon", 12}, {"Hasselblad", 3}, {"Canon", 6}, {"Sony", 6},
                                {"Leica", 4}, {"Ilford", 4}, {"Polaroid", 2}, {"CineStill", 2}, {"Lomography", 2}, {"Agfa", 2}}) {
    if (perBrand[brand] < minimum) std::printf("    %s has only %d looks\n", brand, perBrand[brand]);
    EXPECT(perBrand[brand] >= minimum);
  }
  // Well-known names exist.
  for (auto [brand, name] : {std::pair<const char*, const char*>{"Kodak", "Portra 400"}, {"Kodak", "Ektar 100"}, {"Kodak", "Tri-X 400"}, {"Fujifilm", "Velvia 50"},
                             {"Fujifilm", "Classic Chrome"}, {"Fujifilm", "Acros"}, {"Nikon", "Vivid"}, {"Hasselblad", "Natural Colour"}, {"Leica", "Monochrom"},
                             {"CineStill", "800T"}, {"Ilford", "HP5 Plus 400"}})
    EXPECT(findLook(brand, name) != nullptr);
  // The catalogue JSON carries the metadata a browser needs, and the brand list is stable.
  auto arr = Json::parse(lightspot::looksJson()).take();
  bool sawMono = false;
  for (const Json& l : arr.items()) { EXPECT(l["brand"].isString()); sawMono = sawMono || l["monochrome"].boolean(); }
  EXPECT(sawMono);
}

TEST(every_camera_look_renders_at_every_strength_without_artefacts) {
  ImagePtr src = palette();
  Renderer r(0);
  for (const Preset& p : builtinLooks()) {
    if (p.brand == "LightSpot") continue;
    for (float amount : {0.0f, 0.3f, 0.7f, 1.0f}) {
      auto doc = applyPreset(EditDocument{}, p, amount);
      if (!doc) { std::printf("    %s %s @%.1f: %s\n", p.brand.c_str(), p.name.c_str(), amount, doc.error().message.c_str()); EXPECT(false); continue; }
      RenderOptions ro; ro.useCache = false;
      auto out = r.render(src, doc.value(), ro);
      EXPECT(out.ok());
      if (!out) continue;
      EXPECT(out.value().warnings.empty());
      const Image& im = *out.value().image;
      bool finite = true; float mx = 0;
      for (int y = 0; y < im.height() && finite; y += 2) for (int x = 0; x < im.width() * 4; ++x) { const float v = im.row<float>(y)[x]; if (!std::isfinite(v)) finite = false; mx = std::max(mx, v); }
      EXPECT(finite);
      EXPECT(mx < 8.0f);
    }
    // Strength 1 changes the picture, strength 0 is exactly the original, and a partial strength lies in between.
    ImagePtr full = renderLook(p, src, 1.0f), half = renderLook(p, src, 0.5f), none = renderLook(p, src, 0.0f);
    EXPECT(meanAbsDiff(*none, *src) < 1e-6);
    const double dFull = meanAbsDiff(*full, *src), dHalf = meanAbsDiff(*half, *src);
    if (!(dFull > 0.0015 && dHalf < dFull)) std::printf("    %s %s: change at full %.4f, at half %.4f\n", p.brand.c_str(), p.name.c_str(), dFull, dHalf);
    EXPECT(dFull > 0.0015);
    EXPECT(dHalf < dFull);
  }
}

TEST(monochrome_looks_are_monochrome_and_colour_looks_keep_their_colour) {
  ImagePtr src = palette();
  for (const Preset& p : builtinLooks()) {
    if (p.brand == "LightSpot") continue;
    ImagePtr out = renderLook(p, src);
    double maxChroma = 0;
    for (int y = 0; y < out->height(); y += 2) for (int x = 0; x < out->width(); x += 2) {
      const float* q = px(*out, x, y);
      maxChroma = std::max<double>(maxChroma, std::max({q[0], q[1], q[2]}) - std::min({q[0], q[1], q[2]}));
    }
    if (p.monochrome && !hasToning(p)) {
      if (maxChroma > 0.004) std::printf("    %s %s is not neutral: chroma %.4f\n", p.brand.c_str(), p.name.c_str(), maxChroma);
      EXPECT(maxChroma < 0.004);
    } else if (p.monochrome) {   // toned: tinted but still a single hue family (red > blue everywhere)
      EXPECT(px(*out, 10, 10)[0] >= px(*out, 10, 10)[2]);
    } else {
      const double sat = meanSaturation(*out);
      if (sat < 0.12) std::printf("    %s %s lost its colour (saturation %.3f)\n", p.brand.c_str(), p.name.c_str(), sat);
      EXPECT(sat > 0.12);
    }
  }
}

TEST(looks_have_the_character_of_what_they_are_modelled_on) {
  ImagePtr src = palette();
  auto sat = [&](const char* brand, const char* name) { return meanSaturation(*renderLook(*findLook(brand, name), src)); };
  const double original = meanSaturation(*src);
  // Saturation ordering within families.
  EXPECT(sat("Fujifilm", "Velvia 50") > sat("Fujifilm", "Provia 100F"));
  EXPECT(sat("Fujifilm", "Provia 100F") > sat("Fujifilm", "Classic Chrome"));
  EXPECT(sat("Fujifilm", "Velvia 50") > original * 1.1);
  EXPECT(sat("Fujifilm", "Classic Chrome") < original * 0.85);
  EXPECT(sat("Fujifilm", "Eterna") < original * 0.85);
  EXPECT(sat("Kodak", "Ektar 100") > sat("Kodak", "Portra 400"));
  EXPECT(sat("Kodak", "Ektar 100") > original * 1.05);
  EXPECT(sat("Nikon", "Vivid") > sat("Nikon", "Standard"));
  EXPECT(sat("Nikon", "Standard") > sat("Nikon", "Neutral"));
  EXPECT(sat("Nikon", "Neutral") > sat("Nikon", "Flat"));
  EXPECT(sat("Canon", "Landscape") > sat("Canon", "Standard"));
  EXPECT(sat("Canon", "Standard") > sat("Canon", "Neutral"));
  EXPECT(sat("Sony", "VV (Vivid)") > sat("Sony", "ST (Standard)"));
  // Contrast: Flat flattens, Kodachrome / Classic Neg. add it.
  auto spread = [&](const char* b, const char* name) {   // standard deviation of the encoded luma
    ImagePtr o = renderLook(*findLook(b, name), src);
    double mean = 0, var = 0; int count = 0;
    for (int y = 0; y < o->height(); y += 4) for (int x = 0; x < o->width(); x += 4) { mean += linearToSrgb(luma(px(*o, x, y))); ++count; }
    mean /= count;
    for (int y = 0; y < o->height(); y += 4) for (int x = 0; x < o->width(); x += 4) { const double d = linearToSrgb(luma(px(*o, x, y))) - mean; var += d * d; }
    return std::sqrt(var / count);
  };
  EXPECT(spread("Nikon", "Flat") < spread("Nikon", "Neutral"));
  EXPECT(spread("Kodak", "Kodachrome 64") > spread("Kodak", "Portra 160"));
  EXPECT(spread("Ilford", "Delta 3200") > spread("Ilford", "FP4 Plus 125"));
  EXPECT(spread("Leica", "Monochrom High Contrast") > spread("Leica", "Monochrom"));
  // Warm / cool character: Gold and Nostalgic Neg. warm (red above blue on a neutral grey), Silence and Ektachrome cool.
  ImagePtr grey = solid(40, 40, 0.30f, 0.30f, 0.30f);
  auto warmth = [&](const char* b, const char* n) { ImagePtr o = renderLook(*findLook(b, n), grey); return double(px(*o, 5, 5)[0] - px(*o, 5, 5)[2]); };
  EXPECT(warmth("Kodak", "Gold 200") > 0.01);
  EXPECT(warmth("Fujifilm", "Nostalgic Neg.") > 0.01);
  EXPECT(warmth("Nikon", "Silence") < 0.0);
  EXPECT(warmth("Kodak", "Ektachrome E100") < 0.005);
  // Skin tones are kept: portrait looks may warm or soften them but not change their hue.
  const float skin[3] = {srgbToLinear(0.80f), srgbToLinear(0.58f), srgbToLinear(0.47f)};
  ImagePtr skinPatch = solid(20, 20, skin[0], skin[1], skin[2]);
  for (auto [b, n] : {std::pair<const char*, const char*>{"Kodak", "Portra 400"}, {"Kodak", "Portra 160"}, {"Fujifilm", "Pro 400H"}, {"Fujifilm", "Astia 100F"},
                      {"Nikon", "Portrait"}, {"Hasselblad", "Natural Colour"}, {"Canon", "Portrait"}}) {
    ImagePtr o = renderLook(*findLook(b, n), skinPatch);
    const double shift = hueDistance(hueOf(px(*o, 5, 5)), hueOf(skin));
    if (shift > 14) std::printf("    %s %s moves skin hue by %.1f degrees\n", b, n, shift);
    EXPECT(shift <= 14);
  }
  // Vignetting looks darken the corners; Lomography LC-A strongly.
  ImagePtr flat = solid(300, 200, 0.4f, 0.4f, 0.4f);
  ImagePtr lomo = renderLook(*findLook("Lomography", "LC-A"), flat);
  EXPECT(luma(px(*lomo, 3, 3)) < luma(px(*lomo, 150, 100)) * 0.75f);
}

TEST(cinestill_halation_and_aerochrome_false_colour) {
  // A bright light on a dark ground: 800T glows red around it, 50D much less.
  ImagePtr lamp = makeWorking(400, 300, [](int x, int y, float* p) {
    const bool bright = std::hypot(x - 200.0f, y - 150.0f) < 14;
    p[0] = p[1] = p[2] = bright ? 1.0f : 0.02f;
  });
  // Red-over-blue of the pixels beside the lamp, relative to the same look far from it (so the look's own colour grade cancels).
  auto glowRed = [&](const char* n) {
    ImagePtr o = renderLook(*findLook("CineStill", n), lamp);
    const float* near = px(*o, 200 + 22, 150); const float* far = px(*o, 10, 10);
    return double((near[0] - far[0]) - (near[2] - far[2]));
  };
  EXPECT(glowRed("800T") > glowRed("50D") * 3 + 0.005);
  EXPECT(glowRed("800T") > 0.015);
  // Aerochrome: foliage shifts to red/magenta, blue sky stays blue, neutral grey stays grey.
  const Preset& aero = *findLook("Kodak", "Aerochrome");
  ImagePtr leaf = renderLook(aero, solid(10, 10, srgbToLinear(0.20f), srgbToLinear(0.55f), srgbToLinear(0.18f)));
  ImagePtr sky = renderLook(aero, solid(10, 10, srgbToLinear(0.35f), srgbToLinear(0.55f), srgbToLinear(0.90f)));
  ImagePtr grey = renderLook(aero, solid(10, 10, 0.2f, 0.2f, 0.2f));
  const float* lf = px(*leaf, 2, 2); const float* sk = px(*sky, 2, 2); const float* gr = px(*grey, 2, 2);
  EXPECT(lf[0] > lf[1] * 1.5f);                      // red/magenta foliage
  EXPECT(sk[2] > sk[0] && sk[2] > sk[1]);            // blue sky
  EXPECT(std::fabs(gr[0] - gr[2]) < 0.12f * std::max(gr[0], 0.05f) + 0.03f);
}

TEST(camera_looks_export_in_tiles_exactly_like_the_whole_render) {
  // Grain, vignette, halation, planes and channel mixing all depend on where a pixel is: tiles must agree with the whole.
  auto img = Image::create(300, 200, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 200; ++y) for (int x = 0; x < 300; ++x) {
    uint8_t* q = img->row<uint8_t>(y) + x * 4;
    q[0] = uint8_t(40 + x * 180 / 300 + (((x / 31) + (y / 23)) & 1) * 30); q[1] = uint8_t(30 + y * 190 / 200); q[2] = uint8_t(210 - x * 120 / 300); q[3] = 255;
  }
  Renderer r(0);
  int checked = 0;
  for (const Preset& p : builtinLooks()) {
    if (p.brand == "LightSpot") continue;
    auto doc = applyPreset(EditDocument{}, p, 1.0f).take();
    RenderOptions ro; ro.useCache = false;
    auto whole = toRgba8(*r.render(ImagePtr(img), doc, ro).take().image).take();
    Rgba8ImageSink sink; ExportOptions eo; eo.tileRows = 53; eo.tileCols = 97;
    auto st = r.exportTiled(ImagePtr(img), doc, sink, eo);
    EXPECT(st.ok());
    if (!st) continue;
    int worst = 0;
    for (int y = 0; y < 200; ++y) for (int i = 0; i < 1200; ++i) worst = std::max(worst, std::abs(int(whole->row<uint8_t>(y)[i]) - int(sink.image()->row<uint8_t>(y)[i])));
    if (worst > 1) std::printf("    %s %s: tiled export differs by %d levels\n", p.brand.c_str(), p.name.c_str(), worst);
    EXPECT(worst <= 1);
    ++checked;
  }
  EXPECT(checked >= 80);
}

TEST(every_look_has_a_brand_and_a_description) {
  auto looks = Json::parse(looksJson()).take();
  EXPECT(looks.items().size() >= 100);
  for (const Json& l : looks.items()) {
    if (l["description"].string().empty()) std::printf("    no description: %s\n", l["name"].string().c_str());
    EXPECT(!l["description"].string().empty());
    EXPECT(!l["brand"].string().empty());
  }
}
