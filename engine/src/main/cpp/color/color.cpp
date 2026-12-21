#include "color/color.h"

#include <algorithm>
#include <array>
#include <vector>

#include "base/parallel.h"

namespace lightspot {

namespace {

const std::array<float, 256>& srgb8ToLinearLut() {
  static const std::array<float, 256> lut = [] {
    std::array<float, 256> t{};
    for (int i = 0; i < 256; ++i) t[i] = srgbToLinear(i / 255.0f);
    return t;
  }();
  return lut;
}

}  // namespace

void convertRowToWorking(const Image& in, int y, float* d) { convertRowToWorking(in, y, 0, in.width(), d); }

void convertRowToWorking(const Image& in, int y, int x0, int n, float* d) {
  const bool p3 = hasP3Primaries(in.colorSpace());
  if (in.format() == PixelFormat::RGBA8) {
    const auto& lut = srgb8ToLinearLut();
    const uint8_t* s = in.row<uint8_t>(y) + static_cast<size_t>(x0) * 4;
    for (int x = 0; x < n; ++x, s += 4, d += 4) {
      d[0] = lut[s[0]]; d[1] = lut[s[1]]; d[2] = lut[s[2]];
      d[3] = s[3] * (1.0f / 255.0f);
      if (p3) p3ToSrgbLinear(d);
    }
  } else {
    const float* s = in.row<float>(y) + static_cast<size_t>(x0) * 4;
    const bool encoded = !isLinearSpace(in.colorSpace());
    for (int x = 0; x < n; ++x, s += 4, d += 4) {
      if (encoded) {
        d[0] = srgbToLinear(s[0]); d[1] = srgbToLinear(s[1]); d[2] = srgbToLinear(s[2]);
      } else {
        d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
      }
      d[3] = s[3];
      if (p3) p3ToSrgbLinear(d);
    }
  }
}

Result<MutableImagePtr> toWorking(const Image& in) {
  if (in.alphaMode() == AlphaMode::Premultiplied)
    return makeError(ErrorCode::UnsupportedFormat, "premultiplied input is not supported yet");
  auto out = Image::create(in.width(), in.height(), PixelFormat::RGBA32F, ColorSpace::LinearSRGB,
                           AlphaMode::Straight);
  if (!out) return out;
  Image& dst = *out.value();
  dst.setOrientation(in.orientation());
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) convertRowToWorking(in, y, dst.row<float>(y));
  });
  return out;
}

Result<MutableImagePtr> loadRegionWorking(const Image& in, const Rect& r) {
  if (r.empty() || r.x < 0 || r.y < 0 || r.right() > in.width() || r.bottom() > in.height())
    return makeError(ErrorCode::InvalidArgument, "region outside image");
  if (in.alphaMode() == AlphaMode::Premultiplied)
    return makeError(ErrorCode::UnsupportedFormat, "premultiplied input is not supported yet");
  auto out = Image::create(r.w, r.h, PixelFormat::RGBA32F, ColorSpace::LinearSRGB);
  if (!out) return out;
  Image& dst = *out.value();
  parallelRows(r.h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) convertRowToWorking(in, r.y + y, r.x, r.w, dst.row<float>(y));
  });
  return out;
}

Result<MutableImagePtr> toRgba8(const Image& in, ColorSpace target) {
  if (target != ColorSpace::SRGB && target != ColorSpace::DisplayP3)
    return makeError(ErrorCode::InvalidArgument, "8-bit output must be SRGB or DisplayP3");
  auto out = Image::create(in.width(), in.height(), PixelFormat::RGBA8, target);
  if (!out) return out;
  Image& dst = *out.value();
  dst.setOrientation(in.orientation());
  const bool toP3 = target == ColorSpace::DisplayP3;

  parallelRows(in.height(), [&](int y0, int y1) {
    std::vector<float> tmp(static_cast<size_t>(in.width()) * 4);
    auto q = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    for (int y = y0; y < y1; ++y) {
      uint8_t* d = dst.row<uint8_t>(y);
      if (in.format() == PixelFormat::RGBA8 && in.colorSpace() == target) {
        std::copy_n(in.row<uint8_t>(y), static_cast<size_t>(in.width()) * 4, d);
        continue;
      }
      convertRowToWorking(in, y, tmp.data());
      const float* s = tmp.data();
      for (int x = 0; x < in.width(); ++x, s += 4, d += 4) {
        float c[3] = {s[0], s[1], s[2]};
        if (toP3) srgbToP3Linear(c);
        for (int k = 0; k < 3; ++k) d[k] = q(linearToSrgb(c[k]));
        d[3] = q(s[3]);
      }
    }
  });
  return out;
}

}  // namespace lightspot
