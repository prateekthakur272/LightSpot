#include "image/lowpass.h"

#include <algorithm>
#include <cmath>

#include "color/color.h"
#include "filters/blur.h"

namespace lightspot {

namespace {
int factorFor(float sigma) { return std::max(1, static_cast<int>(sigma / 2.0f)); }
}  // namespace

LowPassBuilder::LowPassBuilder(const PlaneRequest& req, int fullW, int fullH)
    : req_(req), fullW_(fullW), fullH_(fullH), factor_(factorFor(req.sigma)) {
  rw_ = (fullW + factor_ - 1) / factor_;
  rh_ = (fullH + factor_ - 1) / factor_;
  if (req.source == PlaneSource::DarkChannel) {
    sums_.assign(static_cast<size_t>(rw_) * rh_ * 3, 0.0);
    mins_.assign(static_cast<size_t>(rw_) * rh_, 1e30f);
  } else {
    sums_.assign(static_cast<size_t>(rw_) * rh_ * req.channels(), 0.0);
  }
}

void LowPassBuilder::add(const Image& tile, int x0, int y0) {
  if (req_.source == PlaneSource::DarkChannel) {
    for (int y = 0; y < tile.height(); ++y) {
      const int gy = y0 + y;
      if (gy < 0 || gy >= fullH_) continue;
      const float* p = tile.row<float>(y);
      for (int x = 0; x < tile.width(); ++x, p += 4) {
        const int gx = x0 + x;
        if (gx < 0 || gx >= fullW_) continue;
        const size_t cell = static_cast<size_t>(gy / factor_) * rw_ + gx / factor_;
        const float r = std::max(p[0], 0.0f), g = std::max(p[1], 0.0f), b = std::max(p[2], 0.0f);
        mins_[cell] = std::min(mins_[cell], std::min(r, std::min(g, b)));
        sums_[cell * 3] += r; sums_[cell * 3 + 1] += g; sums_[cell * 3 + 2] += b;
      }
    }
    return;
  }
  const int ch = req_.channels();
  const bool luma = req_.source != PlaneSource::Rgb;
  const bool highlight = req_.source == PlaneSource::Highlight;
  const float thr = std::clamp(req_.param, 0.0f, 0.999f), inv = 1.0f / (1.0f - thr);
  for (int y = 0; y < tile.height(); ++y) {
    const int gy = y0 + y;
    if (gy < 0 || gy >= fullH_) continue;
    const float* p = tile.row<float>(y);
    double* row = &sums_[static_cast<size_t>(gy / factor_) * rw_ * ch];
    for (int x = 0; x < tile.width(); ++x, p += 4) {
      const int gx = x0 + x;
      if (gx < 0 || gx >= fullW_) continue;
      double* cell = row + static_cast<size_t>(gx / factor_) * ch;
      const float r = linearToSrgb(p[0]), g = linearToSrgb(p[1]), b = linearToSrgb(p[2]);
      if (highlight) cell[0] += std::max(0.0f, (kLumaR * r + kLumaG * g + kLumaB * b) - thr) * inv;
      else if (luma) cell[0] += kLumaR * r + kLumaG * g + kLumaB * b;
      else { cell[0] += r; cell[1] += g; cell[2] += b; }
    }
  }
}

LowPassPlane LowPassBuilder::finish() {
  const int ch = req_.channels();
  if (req_.source == PlaneSource::DarkChannel) return finishDark();
  LowPassPlane out;
  out.fullW = fullW_; out.fullH = fullH_; out.factor = factor_; out.rw = rw_; out.rh = rh_; out.channels = ch;
  const size_t cells = static_cast<size_t>(rw_) * rh_;
  out.data.assign(cells * ch, 0.0f);
  for (int j = 0; j < rh_; ++j) {
    const int cellH = std::min(factor_, fullH_ - j * factor_);
    for (int i = 0; i < rw_; ++i) {
      const int cellW = std::min(factor_, fullW_ - i * factor_);
      const double n = static_cast<double>(cellW) * cellH;
      for (int c = 0; c < ch; ++c)
        out.data[c * cells + static_cast<size_t>(j) * rw_ + i] = static_cast<float>(sums_[(static_cast<size_t>(j) * rw_ + i) * ch + c] / n);
    }
  }
  const float sigma = req_.sigma / factor_;
  for (int c = 0; c < ch; ++c) {
    std::vector<float> plane(out.data.begin() + c * cells, out.data.begin() + (c + 1) * cells);
    gaussianBlurPlane(plane, rw_, rh_, sigma);
    std::copy(plane.begin(), plane.end(), out.data.begin() + c * cells);
  }
  return out;
}

// Dark channel of the whole image on the reduced grid, plus the atmospheric light and the haze index.
LowPassPlane LowPassBuilder::finishDark() {
  LowPassPlane out;
  out.fullW = fullW_; out.fullH = fullH_; out.factor = factor_; out.rw = rw_; out.rh = rh_; out.channels = 1;
  const size_t cells = static_cast<size_t>(rw_) * rh_;
  std::vector<float> dark(cells, 0.0f);
  for (size_t i = 0; i < cells; ++i) dark[i] = mins_[i] > 1e29f ? 0.0f : mins_[i];

  // Atmospheric light: mean colour of the cells with the brightest dark channel (the haziest 0.1% of the pixels).
  std::vector<size_t> order(cells);
  for (size_t i = 0; i < cells; ++i) order[i] = i;
  const size_t top = std::clamp<size_t>(static_cast<size_t>(0.001 * fullW_ * fullH_ / (static_cast<double>(factor_) * factor_) + 0.5), 1, cells);
  std::partial_sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(top), order.end(), [&](size_t a, size_t b) { return dark[a] > dark[b]; });
  double acc[3] = {0, 0, 0};
  for (size_t k = 0; k < top; ++k) {
    const size_t i = order[k];
    const int ci = static_cast<int>(i % rw_), cj = static_cast<int>(i / rw_);
    const double n = static_cast<double>(std::min(factor_, fullW_ - ci * factor_)) * std::min(factor_, fullH_ - cj * factor_);
    for (int c = 0; c < 3; ++c) acc[c] += sums_[i * 3 + c] / n;
  }
  for (int c = 0; c < 3; ++c) out.aux[c] = static_cast<float>(acc[c] / top);
  double mean = 0;
  for (float d : dark) mean += d;
  out.aux[3] = static_cast<float>(mean / cells);

  // Dilate by one block (a 3x3 minimum: the patch is about three blocks wide), then smooth the blockiness a little.
  std::vector<float> dilated(cells);
  for (int j = 0; j < rh_; ++j)
    for (int i = 0; i < rw_; ++i) {
      float m = 1e30f;
      for (int dj = -1; dj <= 1; ++dj)
        for (int di = -1; di <= 1; ++di) {
          const int ii = std::clamp(i + di, 0, rw_ - 1), jj = std::clamp(j + dj, 0, rh_ - 1);
          m = std::min(m, dark[static_cast<size_t>(jj) * rw_ + ii]);
        }
      dilated[static_cast<size_t>(j) * rw_ + i] = m;
    }
  gaussianBlurPlane(dilated, rw_, rh_, 1.0f);
  out.data = std::move(dilated);
  return out;
}

LowPassPlane buildLowPass(const Image& whole, const PlaneRequest& req) {
  LowPassBuilder b(req, whole.width(), whole.height());
  b.add(whole, 0, 0);
  return b.finish();
}

const LowPassPlane& acquirePlane(const Frame& frame, int slot, const Image& in, const PlaneRequest& req,
                                 std::optional<LowPassPlane>& storage) {
  if (frame.lowPass) {
    const size_t k = static_cast<size_t>(frame.planeBase + slot);
    if (k < frame.lowPass->planes.size()) {
      const LowPassPlane& p = frame.lowPass->planes[k];
      // A plane of the wrong shape (a caller bug) is ignored rather than trusted.
      if (p.fullW == frame.fullW && p.fullH == frame.fullH && p.channels == req.channels() && !p.data.empty()) return p;
    }
  }
  storage = buildLowPass(in, req);
  return *storage;
}

}  // namespace lightspot
