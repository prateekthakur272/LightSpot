#include "gpu/gpu_filters.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "filters/creative.h"
#include "filters/filters.h"
#include "filters/lightroom.h"
#include "gpu/vulkan_compute.h"

namespace lightspot {

namespace {

enum Op : uint32_t { kExposure, kWhiteBalance, kTone, kColor, kCurve, kBrightness, kVignette, kBlackWhite };

float num(const Json& p, const char* key) { return static_cast<float>(p[key].number()); }

CurvePoints curveOf(const Json& j) {
  CurvePoints c;
  for (const Json& p : j.items())
    if (p.isArray() && p.items().size() == 2) c.push_back({static_cast<float>(p.items()[0].number()), static_cast<float>(p.items()[1].number())});
  return c;
}

// Appends a 1024-entry table to the aux buffer and returns its offset.
uint32_t appendTable(std::vector<float>& aux, const std::vector<float>& t) {
  const uint32_t at = static_cast<uint32_t>(aux.size());
  aux.insert(aux.end(), t.begin(), t.end());
  return at;
}

Status pack(const GpuStep& s, const Image& image, GpuDispatch& d, std::vector<float>& aux) {
  const Json& n = s.params;
  const std::string& t = s.type;
  if (t == "exposure") {
    d.op = kExposure; d.p[0] = std::exp2(num(n, "ev"));
  } else if (t == "white-balance") {
    d.op = kWhiteBalance;
    const auto g = whiteBalanceGains(num(n, "temperature"), num(n, "tint"));
    d.p[0] = g[0]; d.p[1] = g[1]; d.p[2] = g[2];
  } else if (t == "tone") {
    d.op = kTone;
    ToneParams tp;
    tp.contrast = num(n, "contrast"); tp.highlights = num(n, "highlights"); tp.shadows = num(n, "shadows");
    tp.whites = num(n, "whites"); tp.blacks = num(n, "blacks");
    d.auxOffset = appendTable(aux, buildToneLut(tp));
  } else if (t == "parametric-curve") {   // the same kernel as tone, with a different table
    d.op = kTone;
    ParametricCurveParams pc;
    pc.highlights = num(n, "highlights"); pc.lights = num(n, "lights"); pc.darks = num(n, "darks"); pc.shadows = num(n, "shadows");
    pc.shadowSplit = num(n, "shadowSplit"); pc.midSplit = num(n, "midSplit"); pc.highlightSplit = num(n, "highlightSplit");
    d.auxOffset = appendTable(aux, buildParametricToneLut(pc));
  } else if (t == "color") {
    d.op = kColor; d.p[0] = num(n, "saturation") / 100.0f; d.p[1] = num(n, "vibrance") / 100.0f;
  } else if (t == "curve") {
    d.op = kCurve;
    d.auxOffset = static_cast<uint32_t>(aux.size());
    for (const char* ch : {"master", "red", "green", "blue"}) appendTable(aux, buildCurveLut(curveOf(n[ch]), 1024));
  } else if (t == "brightness") {
    d.op = kBrightness; d.p[0] = num(n, "amount") / 100.0f;
  } else if (t == "vignette") {
    d.op = kVignette;
    const Frame f = resolveFrame(s.frame, image);
    const float W = static_cast<float>(f.fullW), H = static_cast<float>(f.fullH), L = std::max(W, H);
    d.p[0] = num(n, "amount") / 100.0f * 2.0f;                       // stops
    d.p[1] = num(n, "midpoint") / 100.0f;
    d.p[2] = std::max(0.05f, num(n, "feather") / 100.0f);
    d.p[3] = (num(n, "roundness") + 100.0f) / 200.0f;
    d.p[4] = W; d.p[5] = H; d.p[6] = L;
    d.p[7] = std::sqrt(W * W + H * H) / L;
    d.p[8] = static_cast<float>(f.x0); d.p[9] = static_cast<float>(f.y0);
  } else if (t == "black-white") {
    d.op = kBlackWhite;
    const auto mix = blackWhiteMix(n["filter"].string());
    d.p[0] = mix[0]; d.p[1] = mix[1]; d.p[2] = mix[2];
    d.p[3] = num(n, "contrast") / 100.0f; d.p[4] = num(n, "brightness") / 100.0f; d.p[5] = num(n, "toning") / 100.0f;
    d.p[6] = num(n, "mix") / 100.0f;
  } else {
    return makeError(ErrorCode::InvalidArgument, "operation '" + t + "' has no GPU kernel");
  }
  return Status::Ok();
}

}  // namespace

bool gpuAvailable() { return VulkanCompute::instance() != nullptr; }

const std::string& gpuDeviceName() {
  static const std::string none;
  VulkanCompute* v = VulkanCompute::instance();
  return v ? v->deviceName() : none;
}

bool gpuSupports(const std::string& t) {
  return t == "exposure" || t == "white-balance" || t == "tone" || t == "parametric-curve" || t == "color" || t == "curve" || t == "brightness" || t == "vignette" ||
         t == "black-white";
}

bool gpuWorthIt(const std::vector<std::string>& types) {
  // Approximate CPU cost of each operation relative to the cost of moving the image to the GPU and back (= 1.0),
  // measured on a Snapdragon 6-series phone (see the instrumented timing test).
  double cpuCost = 0;
  for (const std::string& t : types) {
    if (t == "exposure" || t == "white-balance") cpuCost += 0.2;
    else cpuCost += 1.0;   // tone, color, curve, brightness, vignette, black-white: per-pixel pow/exp
  }
  return cpuCost >= 2.0;
}

Result<ImagePtr> gpuRun(const ImagePtr& in, const std::vector<GpuStep>& steps) {
  VulkanCompute* vk = VulkanCompute::instance();
  if (!vk) return makeError(ErrorCode::UnsupportedFormat, "Vulkan is not available");
  if (!in || in->format() != PixelFormat::RGBA32F || in->colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "the GPU path requires linear RGBA32F input");
  std::vector<GpuDispatch> dispatches;
  std::vector<float> aux;
  for (const GpuStep& s : steps) {
    GpuDispatch d;
    if (Status st = pack(s, *in, d, aux); !st) return st.error();
    dispatches.push_back(d);
  }
  auto outR = Image::create(in->width(), in->height(), in->format(), in->colorSpace(), in->alphaMode());
  if (!outR) return outR.error();
  MutableImagePtr out = outR.take();
  out->setOrientation(in->orientation());
  const size_t rowFloats = static_cast<size_t>(in->width()) * 4;
  // One copy each way, between the images and the GPU-visible buffer (rows are copied one by one, so the image
  // storage layout does not matter).
  Status st = vk->run(
      in->width(), in->height(),
      [&](float* gpu) { for (int y = 0; y < in->height(); ++y) std::memcpy(gpu + rowFloats * y, in->row<float>(y), rowFloats * sizeof(float)); },
      dispatches, aux,
      [&](const float* gpu) { for (int y = 0; y < in->height(); ++y) std::memcpy(out->row<float>(y), gpu + rowFloats * y, rowFloats * sizeof(float)); });
  if (!st) return st.error();
  return ImagePtr(out);
}

}  // namespace lightspot
