#include "filters/lut.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <string>

#include "base/parallel.h"
#include "color/color.h"

namespace lightspot {

namespace {

bool parseFloats(std::string_view s, float* out, int n) {
  for (int i = 0; i < n; ++i) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    if (s.empty()) return false;
    size_t len = 0;
    while (len < s.size() && s[len] != ' ' && s[len] != '\t') ++len;
    std::string tok(s.substr(0, len));
    char* end = nullptr;
    out[i] = std::strtof(tok.c_str(), &end);
    if (end != tok.c_str() + tok.size() || !std::isfinite(out[i])) return false;
    s.remove_prefix(len);
  }
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  return s.empty();
}

}  // namespace

Result<std::shared_ptr<const Lut3D>> parseCubeLut(std::string_view text) {
  if (text.size() > kMaxLutFileBytes) return makeError(ErrorCode::InvalidArgument, "LUT file is too large");
  auto lut = std::make_shared<Lut3D>();
  size_t pos = 0, entries = 0;
  int lineNo = 0;
  auto bad = [&](const std::string& m) { return makeError(ErrorCode::ParseError, "LUT line " + std::to_string(lineNo) + ": " + m); };
  while (pos < text.size()) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string_view::npos) eol = text.size();
    std::string_view line = text.substr(pos, eol - pos);
    pos = eol + 1;
    ++lineNo;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
    if (line.empty() || line.front() == '#') continue;

    const char c = line.front();
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.') {  // data row
      if (lut->size == 0) return bad("data before LUT_3D_SIZE");
      float v[3];
      if (!parseFloats(line, v, 3)) return bad("expected three numbers");
      if (entries >= static_cast<size_t>(lut->size) * lut->size * lut->size) return bad("more entries than LUT_3D_SIZE^3");
      lut->table.insert(lut->table.end(), v, v + 3);
      ++entries;
      continue;
    }
    const size_t sp = line.find_first_of(" \t");
    const std::string_view key = line.substr(0, sp);
    const std::string_view rest = sp == std::string_view::npos ? std::string_view{} : line.substr(sp + 1);
    if (key == "LUT_3D_SIZE") {
      float n;
      if (!parseFloats(rest, &n, 1) || n != std::floor(n) || n < 2 || n > kMaxLutSize) return bad("LUT_3D_SIZE must be an integer in 2.." + std::to_string(kMaxLutSize));
      if (lut->size != 0) return bad("duplicate LUT_3D_SIZE");
      lut->size = static_cast<int>(n);
      lut->table.reserve(static_cast<size_t>(lut->size) * lut->size * lut->size * 3);
    } else if (key == "LUT_1D_SIZE" || key == "LUT_1D_INPUT_RANGE" || key == "LUT_3D_INPUT_RANGE") {
      if (key == "LUT_1D_SIZE") return bad("1D LUTs are not supported");
      float r[2];
      if (!parseFloats(rest, r, 2) || !(r[1] > r[0])) return bad("bad input range");
      for (int i = 0; i < 3; ++i) { lut->domainMin[i] = r[0]; lut->domainMax[i] = r[1]; }
    } else if (key == "DOMAIN_MIN" || key == "DOMAIN_MAX") {
      float v[3];
      if (!parseFloats(rest, v, 3)) return bad("expected three numbers");
      std::memcpy(key == "DOMAIN_MIN" ? lut->domainMin : lut->domainMax, v, sizeof v);
    } else if (key == "TITLE") {
      // ignored
    } else {
      return bad("unknown keyword '" + std::string(key) + "'");
    }
  }
  if (lut->size == 0) return makeError(ErrorCode::ParseError, "LUT has no LUT_3D_SIZE");
  const size_t expect = static_cast<size_t>(lut->size) * lut->size * lut->size;
  if (entries != expect)
    return makeError(ErrorCode::ParseError, "LUT has " + std::to_string(entries) + " entries, expected " + std::to_string(expect));
  for (int i = 0; i < 3; ++i)
    if (!(lut->domainMax[i] > lut->domainMin[i])) return makeError(ErrorCode::ParseError, "DOMAIN_MAX must exceed DOMAIN_MIN");
  return std::shared_ptr<const Lut3D>(lut);
}

Result<MutableImagePtr> applyLut(const Image& in, const Lut3D& lut, float amount) {
  if (in.format() != PixelFormat::RGBA32F || in.colorSpace() != ColorSpace::LinearSRGB)
    return makeError(ErrorCode::UnsupportedFormat, "operation requires linear RGBA32F input");
  auto outR = in.clone();
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  const int N = lut.size, N2 = N * N;
  const float* T = lut.table.data();
  const float amt = std::clamp(amount, 0.0f, 1.0f);
  float scale[3], offs[3];
  for (int c = 0; c < 3; ++c) {
    scale[c] = (N - 1) / (lut.domainMax[c] - lut.domainMin[c]);
    offs[c] = -lut.domainMin[c] * scale[c];
  }
  parallelRows(in.height(), [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* p = out->row<float>(y);
      for (int x = 0; x < in.width(); ++x, p += 4) {
        float e[3], f[3];
        int i0[3], i1[3];
        for (int c = 0; c < 3; ++c) {
          e[c] = std::clamp(linearToSrgb(p[c]), 0.0f, 1.0f);
          const float g = std::clamp(e[c] * scale[c] + offs[c], 0.0f, float(N - 1));
          i0[c] = std::min(static_cast<int>(g), N - 2);
          i1[c] = i0[c] + 1;
          f[c] = g - i0[c];
        }
        float res[3] = {0, 0, 0};
        for (int corner = 0; corner < 8; ++corner) {
          const int dr = corner & 1, dg = (corner >> 1) & 1, db = (corner >> 2) & 1;
          const float w = (dr ? f[0] : 1 - f[0]) * (dg ? f[1] : 1 - f[1]) * (db ? f[2] : 1 - f[2]);
          if (w == 0) continue;
          const float* t = T + 3 * ((dr ? i1[0] : i0[0]) + (dg ? i1[1] : i0[1]) * N + (db ? i1[2] : i0[2]) * N2);
          res[0] += w * t[0]; res[1] += w * t[1]; res[2] += w * t[2];
        }
        for (int c = 0; c < 3; ++c) p[c] = srgbToLinear(std::max(0.0f, e[c] + (res[c] - e[c]) * amt));
      }
    }
  });
  return out;
}

}  // namespace lightspot
