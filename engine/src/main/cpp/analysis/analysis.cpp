#include "analysis/analysis.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "color/color.h"
#include "filters/blur.h"
#include "filters/filters.h"
#include "filters/lightroom.h"
#include "geometry/resample.h"

namespace lightspot {

namespace {

constexpr float kPi = 3.14159265f;

// The image scaled so its long edge is at most `maxEdge`, in the working format.
Result<MutableImagePtr> proxyOf(const Image& in, int maxEdge) {
  const int longest = std::max(in.width(), in.height());
  const double k = longest > maxEdge ? double(maxEdge) / longest : 1.0;
  return resizeToWorking(in, std::max(1, int(std::lround(in.width() * k))), std::max(1, int(std::lround(in.height() * k))));
}

float percentile(const std::vector<int>& hist, long long total, double p) {
  const long long target = static_cast<long long>(p * total);
  long long acc = 0;
  for (size_t i = 0; i < hist.size(); ++i) {
    acc += hist[i];
    if (acc > target) return (static_cast<float>(i) + 0.5f) / hist.size();
  }
  return 1.0f;
}

double roundTo(double v) { return std::round(v); }

}  // namespace

namespace {

// Finds the temperature / tint whose white balance gains are closest (in log space) to `want` (G = 1 normalised like
// whiteBalanceGains). Returns the squared log error.
double fitWhiteBalance(const std::array<float, 3>& want, float& temperature, float& tint) {
  auto error = [&](float t, float ti) {
    const auto g = whiteBalanceGains(t, ti);
    double e = 0;
    for (int c = 0; c < 3; ++c) { const double d = std::log(g[c]) - std::log(want[c]); e += d * d; }
    return e;
  };
  double best = 1e30;
  float bt = 6500, bi = 0;
  for (int i = 0; i < 70; ++i) {
    const float t = 2500.0f * std::pow(25000.0f / 2500.0f, i / 69.0f);
    for (float ti = -150; ti <= 150; ti += 15) {
      const double e = error(t, ti);
      if (e < best) { best = e; bt = t; bi = ti; }
    }
  }
  float stepT = bt * 0.06f, stepI = 8.0f;   // refine around the best grid point
  for (int it = 0; it < 14; ++it) {
    for (float dt : {-stepT, 0.0f, stepT})
      for (float di : {-stepI, 0.0f, stepI}) {
        const float t = std::clamp(bt + dt, 2500.0f, 25000.0f), ti = std::clamp(bi + di, -150.0f, 150.0f);
        const double e = error(t, ti);
        if (e < best) { best = e; bt = t; bi = ti; }
      }
    stepT *= 0.6f; stepI *= 0.6f;
  }
  temperature = bt; tint = bi;
  return best;
}

}  // namespace

Result<Preset> suggestAutoEnhance(const Image& image, const AutoOptions& options) {
  auto proxy = proxyOf(image, 256);
  if (!proxy) return proxy.error();
  const Image& img = *proxy.value();

  std::vector<int> hist(256, 0);
  double sumSat = 0;
  // Neutral candidates for the white balance: mid-bright, unclipped, not very colourful pixels.
  struct Candidate { float rgb[3]; float lrg, lbg; };   // linear colour and its log chromaticity
  std::vector<Candidate> candidates;
  std::vector<float> maxChannel;   // brightest linear channel of every pixel, to see how much a brighter exposure would clip
  maxChannel.reserve(static_cast<size_t>(img.width()) * img.height());
  long long n = 0;
  for (int y = 0; y < img.height(); ++y) {
    const float* p = img.row<float>(y);
    for (int x = 0; x < img.width(); ++x, p += 4) {
      const float e[3] = {linearToSrgb(p[0]), linearToSrgb(p[1]), linearToSrgb(p[2])};
      const float L = std::clamp(kLumaR * e[0] + kLumaG * e[1] + kLumaB * e[2], 0.0f, 1.0f);
      ++hist[std::min(255, int(L * 256))];
      const float mx = std::max({e[0], e[1], e[2]}), mn = std::min({e[0], e[1], e[2]});
      const float sat = mx > 1e-4f ? (mx - mn) / mx : 0.0f;
      sumSat += sat;
      maxChannel.push_back(std::max({p[0], p[1], p[2]}));
      if (L > 0.12f && L < 0.92f && mx < 0.97f && sat < 0.5f && p[0] > 1e-4f && p[1] > 1e-4f && p[2] > 1e-4f)
        candidates.push_back({{p[0], p[1], p[2]}, std::log(p[0] / p[1]), std::log(p[2] / p[1])});
      ++n;
    }
  }
  if (n == 0) return makeError(ErrorCode::InvalidArgument, "empty image");

  const float p01 = percentile(hist, n, 0.01), p05 = percentile(hist, n, 0.05), p10 = percentile(hist, n, 0.10);
  const float p50 = percentile(hist, n, 0.50), p95 = percentile(hist, n, 0.95), p99 = percentile(hist, n, 0.99);

  Preset preset;
  preset.name = "Auto";
  auto add = [&](const char* type, Json params) {
    Operation op;
    op.type = op.id = type;
    op.params = std::move(params);
    preset.operations.push_back(std::move(op));
  };

  // White balance: the neutral-looking pixels should be grey. The candidates are every unclipped, mid-bright, not too
  // colourful pixel; coloured objects among them would drag a plain average, so only the pixels whose chromaticity is
  // close to the *median* chromaticity (the dominant surface colour: walls, pavement, sky-lit greys) are averaged. Still a
  // grey-world assumption, wrong for scenes with no neutrals (a sunset, a field), so require enough pixels, a clear cast and a
  // good fit, and apply only 70% of the correction.
  if (options.whiteBalance && !candidates.empty() && static_cast<long long>(candidates.size()) >= n / 14) {
    auto median = [&](float Candidate::*field) {
      std::vector<float> v;
      v.reserve(candidates.size());
      for (const Candidate& c : candidates) v.push_back(c.*field);
      std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
      return v[v.size() / 2];
    };
    const float mrg = median(&Candidate::lrg), mbg = median(&Candidate::lbg);
    double mean[3] = {0, 0, 0};
    long long used = 0;
    for (const Candidate& c : candidates)
      if (std::fabs(c.lrg - mrg) < 0.2f && std::fabs(c.lbg - mbg) < 0.2f) {
        for (int k = 0; k < 3; ++k) mean[k] += c.rgb[k];
        ++used;
      }
    if (used > 0 && used >= n / 14) {
      for (double& m : mean) m /= used;
      const double castStops = std::fabs(std::log2(mean[0] / mean[2]));
      // A real illuminant moves red against blue. A large green/magenta offset means the dominant surface is itself coloured
      // (foliage, a red wall): treating it as neutral would turn a correct picture magenta, so do not propose anything.
      const double greenOffset = std::fabs(std::log2(mean[1] / std::sqrt(mean[0] * mean[2])));
      if (castStops > 0.2 && greenOffset < 0.3) {
        std::array<float, 3> want;
        for (int c = 0; c < 3; ++c) want[c] = static_cast<float>(std::pow(mean[1] / mean[c], 0.7));   // 70% of the correction
        const float norm = kLumaR * want[0] + kLumaG * want[1] + kLumaB * want[2];
        for (float& v : want) v /= norm;
        float temperature, tint;
        if (fitWhiteBalance(want, temperature, tint) < 0.02 && std::fabs(tint) <= 60) {   // expressible, and a plausible illuminant tint
          Json wb = Json::object();
          wb.set("temperature", std::round(temperature / 50.0f) * 50.0);
          if (std::fabs(tint) >= 4) wb.set("tint", std::round(tint));
          add("white-balance", std::move(wb));
        }
      }
    }
  }

  // Exposure: bring the median towards a mid-grey, damped (a dark night scene should stay dark).
  double ev = std::log2(std::max(1e-4f, srgbToLinear(0.46f)) / std::max(1e-4f, srgbToLinear(std::max(p50, 0.02f)))) * 0.6;
  ev = std::clamp(ev, -1.2, 1.2);
  if (ev > 0 && !maxChannel.empty()) {
    // Brightening must not blow out the picture: allow at most 2% more of it to reach white than already does (a portrait
    // against a bright wall is "dark" by its median but must not lose the wall). The shadows are lifted by the tone step instead.
    std::vector<float> sorted = maxChannel;
    const size_t total = sorted.size();
    size_t already = 0;
    for (float v : sorted) if (v >= 0.995f) ++already;
    const double allowed = std::min(1.0, static_cast<double>(already) / total + 0.02);
    const size_t qi = std::min(total - 1, static_cast<size_t>((1.0 - allowed) * static_cast<double>(total - 1)));
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(qi), sorted.end());
    const float vq = sorted[qi];
    const double evCap = vq > 1e-4f ? std::log2(1.0 / vq) : 12.0;   // the gain at which the top `allowed` fraction just reaches white
    ev = std::min(ev, std::max(0.0, evCap));
  }
  const bool medianIsFine = p50 >= 0.38f && p50 <= 0.58f;  // a broad comfortable zone: do not fiddle
  if (options.tone && !medianIsFine && std::fabs(ev) >= 0.1) add("exposure", Json::object().set("ev", std::round(ev * 20) / 20));

  // Dehaze: a hazy picture has a bright dark channel and a compressed tonal range.
  double dehaze = 0;
  if (options.dehaze) {
    const LowPassPlane dark = buildLowPass(img, dehazePlanes(img.width(), img.height())[0]);
    const double haze = dark.aux[3];   // mean dark channel (linear): ~0.02 clear, > 0.15 clearly veiled
    // Neutral greys also have a bright dark channel, so the haze index alone gives false positives. Real haze also lifts
    // the blacks and compresses the tonal range: require both.
    const bool veiled = p05 > 0.12f && (p95 - p05) < 0.6f;
    dehaze = veiled ? std::clamp((haze - 0.12) * 220.0 + (0.6 - (p95 - p05)) * 30.0, 0.0, 50.0) : 0.0;
    if (dehaze < 8) dehaze = 0;
    if (dehaze > 0) add("dehaze", Json::object().set("amount", std::round(dehaze)));
  }

  if (options.tone) {
    Json tone = Json::object();
    bool anyTone = false;
    auto setTone = [&](const char* key, double v) {
      v = roundTo(v);
      if (v != 0) { tone.set(key, v); anyTone = true; }
    };
    setTone("shadows", std::clamp((0.16 - p10) * 400.0, 0.0, 60.0));
    setTone("highlights", -std::clamp((p95 - 0.92) * 800.0, 0.0, 60.0));
    // Dehaze already stretches the range: do not ask for the same contrast twice.
    setTone("contrast", std::clamp((0.62 - (p95 - p05)) * 120.0, -10.0, 40.0) * (dehaze > 0 ? 0.4 : 1.0));
    setTone("whites", p99 < 0.93 ? std::clamp((0.96 - p99) * 200.0, 0.0, 25.0) : 0.0);
    setTone("blacks", p01 > 0.04 ? -std::clamp((p01 - 0.02) * 250.0, 0.0, 25.0) : 0.0);
    if (anyTone) add("tone", std::move(tone));
  }

  if (options.color) {
    const double meanSat = sumSat / n;
    const double vibrance = roundTo(meanSat < 0.3 ? std::clamp((0.3 - meanSat) * 150.0 + 8.0, 0.0, 30.0) : 8.0);
    if (vibrance > 0) add("color", Json::object().set("vibrance", vibrance));
  }
  return preset;
}

Result<HorizonResult> detectHorizon(const Image& image) {
  auto proxy = proxyOf(image, 512);
  if (!proxy) return proxy.error();
  const Image& img = *proxy.value();
  const int w = img.width(), h = img.height();
  HorizonResult out;
  if (w < 16 || h < 16) return out;

  std::vector<float> L(static_cast<size_t>(w) * h);
  for (int y = 0; y < h; ++y) {
    const float* p = img.row<float>(y);
    for (int x = 0; x < w; ++x, p += 4)
      L[static_cast<size_t>(y) * w + x] = kLumaR * linearToSrgb(p[0]) + kLumaG * linearToSrgb(p[1]) + kLumaB * linearToSrgb(p[2]);
  }
  // Smooth first: on hard, pixelated edges (stair-steps) the gradient direction snaps to the axes and
  // hides the tilt; a small blur restores the sub-pixel direction.
  gaussianBlurPlane(L, w, h, 1.6f);
  // Sobel gradients and their magnitude.
  std::vector<float> gx(L.size(), 0), gy(L.size(), 0), mag(L.size(), 0);
  std::vector<float> sorted;
  for (int y = 1; y < h - 1; ++y)
    for (int x = 1; x < w - 1; ++x) {
      auto at = [&](int dx, int dy) { return L[static_cast<size_t>(y + dy) * w + x + dx]; };
      const float sx = (at(1, -1) + 2 * at(1, 0) + at(1, 1)) - (at(-1, -1) + 2 * at(-1, 0) + at(-1, 1));
      const float sy = (at(-1, 1) + 2 * at(0, 1) + at(1, 1)) - (at(-1, -1) + 2 * at(0, -1) + at(1, -1));
      const size_t i = static_cast<size_t>(y) * w + x;
      gx[i] = sx; gy[i] = sy; mag[i] = std::sqrt(sx * sx + sy * sy);
      sorted.push_back(mag[i]);
    }
  if (sorted.empty()) return out;
  std::nth_element(sorted.begin(), sorted.begin() + sorted.size() * 9 / 10, sorted.end());
  const float threshold = std::max(0.08f, sorted[sorted.size() * 9 / 10] * 0.5f);

  constexpr float kRange = 20.0f, kBin = 0.25f;
  constexpr int kBins = static_cast<int>(2 * kRange / kBin);
  std::vector<double> hist(kBins, 0.0);
  double strongEdges = 0;
  for (int y = 1; y < h - 1; ++y)
    for (int x = 1; x < w - 1; ++x) {
      const size_t i = static_cast<size_t>(y) * w + x;
      if (mag[i] < threshold) continue;
      strongEdges += 1;
      // Direction of the edge line = gradient direction + 90 degrees; fold into [-45, 45) around the nearest axis.
      float deg = std::atan2(gy[i], gx[i]) * 180.0f / kPi + 90.0f;
      deg = std::fmod(deg, 90.0f);
      if (deg >= 45.0f) deg -= 90.0f;
      if (deg < -45.0f) deg += 90.0f;
      if (deg <= -kRange || deg >= kRange) continue;
      hist[std::min(kBins - 1, int((deg + kRange) / kBin))] += mag[i];
    }
  if (strongEdges < 150) return out;

  // Smooth (about +-0.75 degrees) and take the peak.
  std::vector<double> smooth(kBins, 0.0);
  double total = 0;
  for (int i = 0; i < kBins; ++i) {
    total += hist[i];
    for (int d = -3; d <= 3; ++d) {
      const int j = i + d;
      if (j >= 0 && j < kBins) smooth[i] += hist[j] * (4 - std::abs(d));
    }
  }
  if (total <= 0) return out;
  int best = 0;
  for (int i = 1; i < kBins; ++i) if (smooth[i] > smooth[best]) best = i;
  // Refine with the centroid of the peak neighbourhood.
  double num = 0, den = 0;
  for (int j = std::max(0, best - 4); j <= std::min(kBins - 1, best + 4); ++j) { num += hist[j] * (j + 0.5); den += hist[j]; }
  const float dev = den > 0 ? float(num / den) * kBin - kRange : (best + 0.5f) * kBin - kRange;
  out.confidence = static_cast<float>(std::min(1.0, den / total));
  // A real tilt concentrates edge mass: far above a uniform spread over the +-20 degree range.
  const double uniform = 9.0 * kBin / (2 * kRange);
  out.found = out.confidence > std::max(0.12, 2.5 * uniform);
  out.angleDegrees = -dev;
  return out;
}

Result<std::vector<BlemishSpot>> detectBlemishes(const Image& image, const BlemishOptions& opt) {
  auto proxy = proxyOf(image, 1400);
  if (!proxy) return proxy.error();
  const Image& img = *proxy.value();
  const int w = img.width(), h = img.height();
  const float le = float(std::max(w, h));
  const float sens = std::clamp(opt.sensitivity / 100.0f, 0.0f, 1.0f);
  const float maxR = std::max(2.0f, opt.maxRadius * le);   // in proxy pixels
  std::vector<BlemishSpot> spots;
  if (w < 24 || h < 24) return spots;

  // Encoded luminance, a lightly smoothed copy and a large-scale background; the difference is the "spot signal".
  std::vector<float> L(size_t(w) * h);
  for (int y = 0; y < h; ++y) {
    const float* p = img.row<float>(y);
    for (int x = 0; x < w; ++x, p += 4)
      L[size_t(y) * w + x] = kLumaR * linearToSrgb(p[0]) + kLumaG * linearToSrgb(p[1]) + kLumaB * linearToSrgb(p[2]);
  }
  std::vector<float> small = L, bg = L;
  gaussianBlurPlane(small, w, h, 0.7f);
  gaussianBlurPlane(bg, w, h, std::max(4.0f, 2.2f * maxR));
  std::vector<float> r(L.size());
  for (size_t i = 0; i < r.size(); ++i) r[i] = small[i] - bg[i];

  // Noise level of the signal: median absolute deviation.
  std::vector<float> absr(r.size());
  for (size_t i = 0; i < r.size(); ++i) absr[i] = std::fabs(r[i]);
  std::vector<float> tmp = absr;
  std::nth_element(tmp.begin(), tmp.begin() + tmp.size() / 2, tmp.end());
  const float sigma = 1.4826f * tmp[tmp.size() / 2];
  const float thr = std::max(0.02f, sigma * (9.0f - 6.0f * sens));

  std::vector<uint8_t> seen(r.size(), 0);
  std::vector<int> stack, comp;
  for (int sign : {-1, 1}) {
    if ((sign < 0 && !opt.dark) || (sign > 0 && !opt.bright)) continue;
    std::fill(seen.begin(), seen.end(), uint8_t(0));
    auto hit = [&](size_t i) { return sign * r[i] > thr; };
    for (int y0 = 1; y0 < h - 1; ++y0) for (int x0 = 1; x0 < w - 1; ++x0) {
      const size_t i0 = size_t(y0) * w + x0;
      if (seen[i0] || !hit(i0)) continue;
      // Flood fill one connected component.
      comp.clear(); stack.assign(1, int(i0)); seen[i0] = 1;
      int minX = x0, maxX = x0, minY = y0, maxY = y0;
      bool tooBig = false;
      while (!stack.empty()) {
        const int idx = stack.back(); stack.pop_back();
        comp.push_back(idx);
        const int cx = idx % w, cy = idx / w;
        minX = std::min(minX, cx); maxX = std::max(maxX, cx); minY = std::min(minY, cy); maxY = std::max(maxY, cy);
        if (comp.size() > size_t(kPi * maxR * maxR * 1.6f) + 8) tooBig = true;   // keep flooding (to mark it seen) but stop growing the list
        static const int nx[4] = {1, -1, 0, 0}, ny[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; ++k) {
          const int xx = cx + nx[k], yy = cy + ny[k];
          if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
          const size_t j = size_t(yy) * w + xx;
          if (seen[j] || !hit(j)) continue;
          seen[j] = 1;
          stack.push_back(int(j));
        }
        if (tooBig && stack.size() > 4096) { stack.clear(); break; }
      }
      if (tooBig) continue;
      const int bw = maxX - minX + 1, bh = maxY - minY + 1, area = int(comp.size());
      if (area < 3 || bw > 2.0f * maxR + 2 || bh > 2.0f * maxR + 2) continue;
      if (std::max(bw, bh) > 2.4f * std::min(bw, bh)) continue;                          // thin lines, hairs, scratches
      if (area < 0.45f * kPi / 4.0f * bw * bh * 1.27f) continue;                         // not blob-like (compactness)
      double sum = 0, cxs = 0, cys = 0;
      for (int idx : comp) { sum += sign * r[idx]; cxs += idx % w; cys += idx / w; }
      const float strength = float(sum / area);
      // Isolation: the ring around the blob must be calm, otherwise this is texture rather than a lone spot.
      const int pad = 4;
      double ringAbs = 0; long ringN = 0;
      for (int y = std::max(0, minY - pad); y <= std::min(h - 1, maxY + pad); ++y)
        for (int x = std::max(0, minX - pad); x <= std::min(w - 1, maxX + pad); ++x) {
          if (x >= minX - 1 && x <= maxX + 1 && y >= minY - 1 && y <= maxY + 1) continue;
          ringAbs += std::fabs(r[size_t(y) * w + x]); ++ringN;
        }
      if (ringN && ringAbs / ringN > 0.35f * strength) continue;
      BlemishSpot s;
      s.x = float(cxs / area + 0.5) / w; s.y = float(cys / area + 0.5) / h;
      s.radius = (0.5f * std::max(bw, bh) + 2.0f) / le;
      s.strength = std::min(1.0f, strength);
      spots.push_back(s);
    }
  }
  std::sort(spots.begin(), spots.end(), [](const BlemishSpot& a, const BlemishSpot& b) { return a.strength > b.strength; });
  if (int(spots.size()) > opt.maxSpots) spots.resize(size_t(std::max(0, opt.maxSpots)));
  return spots;
}

}  // namespace lightspot
