#include "geometry/resample.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

// For each destination index: a contiguous run of source taps with weights.
struct Taps {
  std::vector<int> first;
  std::vector<int> count;
  std::vector<float> weights;  // maxCount per destination, row-major
  int maxCount = 0;
};

Taps buildTaps(int srcSize, int dstSize) {
  Taps t;
  const double scale = static_cast<double>(srcSize) / dstSize;
  const double filterScale = std::max(1.0, scale);
  const double support = filterScale;  // triangle filter has radius 1
  t.maxCount = static_cast<int>(std::ceil(support * 2)) + 2;
  t.first.resize(dstSize);
  t.count.resize(dstSize);
  t.weights.assign(static_cast<size_t>(dstSize) * t.maxCount, 0.0f);
  for (int i = 0; i < dstSize; ++i) {
    const double center = (i + 0.5) * scale;
    int lo = std::max(0, static_cast<int>(std::floor(center - support)));
    int hi = std::min(srcSize, static_cast<int>(std::ceil(center + support)));
    if (hi <= lo) { lo = std::min(std::max(0, static_cast<int>(center)), srcSize - 1); hi = lo + 1; }
    hi = std::min(hi, lo + t.maxCount);
    double sum = 0;
    float* w = &t.weights[static_cast<size_t>(i) * t.maxCount];
    for (int j = lo; j < hi; ++j) {
      double d = std::fabs((j + 0.5 - center) / filterScale);
      double v = std::max(0.0, 1.0 - d);
      w[j - lo] = static_cast<float>(v);
      sum += v;
    }
    if (sum <= 0) { w[0] = 1; sum = 1; hi = lo + 1; }
    for (int j = lo; j < hi; ++j) w[j - lo] = static_cast<float>(w[j - lo] / sum);
    t.first[i] = lo;
    t.count[i] = hi - lo;
  }
  return t;
}

}  // namespace

namespace {

Result<MutableImagePtr> resizeImpl(const Image& in, int dw, int dh, bool toWorkingSpace) {
  if (dw <= 0 || dh <= 0) return makeError(ErrorCode::InvalidArgument, "bad resize target");
  if (!toWorkingSpace && in.format() != PixelFormat::RGBA32F)
    return makeError(ErrorCode::UnsupportedFormat, "resize requires RGBA32F input");
  if (in.alphaMode() == AlphaMode::Premultiplied)
    return makeError(ErrorCode::UnsupportedFormat, "premultiplied input is not supported yet");

  auto outR = Image::create(dw, dh, PixelFormat::RGBA32F,
                            toWorkingSpace ? ColorSpace::LinearSRGB : in.colorSpace(), in.alphaMode());
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());

  const int sw = in.width(), sh = in.height();
  const Taps hx = buildTaps(sw, dw);
  const Taps vy = buildTaps(sh, dh);

  // Horizontal pass into a premultiplied intermediate (dw x sh).
  std::vector<float> mid;
  try {
    mid.resize(static_cast<size_t>(dw) * sh * 4);
  } catch (const std::bad_alloc&) {
    return makeError(ErrorCode::OutOfMemory, "cannot allocate resize buffer");
  }
  parallelRows(sh, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      std::vector<float> rowBuf;
      const float* s;
      if (toWorkingSpace) {
        rowBuf.resize(static_cast<size_t>(sw) * 4);
        convertRowToWorking(in, y, rowBuf.data());
        s = rowBuf.data();
      } else {
        s = in.row<float>(y);
      }
      float* m = &mid[static_cast<size_t>(y) * dw * 4];
      for (int x = 0; x < dw; ++x, m += 4) {
        const float* w = &hx.weights[static_cast<size_t>(x) * hx.maxCount];
        float r = 0, g = 0, b = 0, a = 0;
        for (int k = 0; k < hx.count[x]; ++k) {
          const float* p = s + static_cast<size_t>(hx.first[x] + k) * 4;
          const float wa = w[k] * p[3];
          r += p[0] * wa; g += p[1] * wa; b += p[2] * wa; a += w[k] * p[3];
        }
        m[0] = r; m[1] = g; m[2] = b; m[3] = a;
      }
    }
  });

  // Vertical pass, then un-premultiply.
  parallelRows(dh, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = out->row<float>(y);
      const float* w = &vy.weights[static_cast<size_t>(y) * vy.maxCount];
      for (int x = 0; x < dw; ++x, d += 4) {
        float r = 0, g = 0, b = 0, a = 0;
        for (int k = 0; k < vy.count[y]; ++k) {
          const float* p = &mid[(static_cast<size_t>(vy.first[y] + k) * dw + x) * 4];
          r += p[0] * w[k]; g += p[1] * w[k]; b += p[2] * w[k]; a += p[3] * w[k];
        }
        if (a > 1e-8f) { d[0] = r / a; d[1] = g / a; d[2] = b / a; }
        else { d[0] = d[1] = d[2] = 0; }
        d[3] = std::min(a, 1.0f);
      }
    }
  });
  return out;
}

}  // namespace

Result<MutableImagePtr> resize(const Image& in, int dw, int dh) { return resizeImpl(in, dw, dh, false); }
Result<MutableImagePtr> resizeToWorking(const Image& in, int dw, int dh) { return resizeImpl(in, dw, dh, true); }

}  // namespace lightspot
