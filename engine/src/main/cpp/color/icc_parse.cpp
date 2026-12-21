#include <algorithm>
#include <cmath>
#include <cstring>

#include "color/color.h"
#include "color/icc.h"

namespace lightspot {

namespace {

struct Reader {
  const uint8_t* d;
  size_t n;
  bool has(size_t o, size_t len) const { return o <= n && len <= n - o; }
  uint32_t u32(size_t o) const { return (uint32_t(d[o]) << 24) | (uint32_t(d[o + 1]) << 16) | (uint32_t(d[o + 2]) << 8) | d[o + 3]; }
  uint32_t u16(size_t o) const { return (uint32_t(d[o]) << 8) | d[o + 1]; }
  double s15(size_t o) const { return static_cast<int32_t>(u32(o)) / 65536.0; }
  bool tag(const char* sig, size_t& off, size_t& size) const {
    if (!has(128, 4)) return false;
    const uint32_t count = u32(128);
    if (count > 200 || !has(132, size_t(count) * 12)) return false;
    for (uint32_t i = 0; i < count; ++i) {
      const size_t e = 132 + size_t(i) * 12;
      if (std::memcmp(d + e, sig, 4) != 0) continue;
      off = u32(e + 4);
      size = u32(e + 8);
      return has(off, size);
    }
    return false;
  }
};

bool readXyz(const Reader& r, const char* sig, double out[3]) {
  size_t o, s;
  if (!r.tag(sig, o, s) || s < 20 || std::memcmp(r.d + o, "XYZ ", 4) != 0) return false;
  for (int i = 0; i < 3; ++i) out[i] = r.s15(o + 8 + 4 * i);
  return std::isfinite(out[0] + out[1] + out[2]);
}

// Evaluates a tone curve tag at x in [0,1] (device value -> linear). False if the tag is unusable.
struct Curve {
  std::vector<float> table;   // 'curv' with many samples
  double gamma = 1.0;         // 'curv' with 0 (identity) or 1 entry
  int paraType = -1;          // 'para'
  double p[7] = {1, 1, 0, 0, 0, 0, 0};

  double eval(double x) const {
    x = std::clamp(x, 0.0, 1.0);
    if (paraType >= 0) {
      const double g = p[0], a = p[1], b = p[2], c = p[3], dd = p[4], e = p[5], f = p[6];
      double y;
      switch (paraType) {
        case 0: y = std::pow(x, g); break;
        case 1: y = x >= -b / a ? std::pow(a * x + b, g) : 0.0; break;
        case 2: y = x >= -b / a ? std::pow(a * x + b, g) + c : c; break;
        case 3: y = x >= dd ? std::pow(a * x + b, g) : c * x; break;
        default: y = x >= dd ? std::pow(a * x + b, g) + e : c * x + f; break;
      }
      return std::isfinite(y) ? std::clamp(y, 0.0, 1.0) : 0.0;
    }
    if (!table.empty()) {
      const double pos = x * (table.size() - 1);
      const size_t i = std::min(static_cast<size_t>(pos), table.size() - 2);
      return table[i] + (table[i + 1] - table[i]) * (pos - i);
    }
    return std::pow(x, gamma);
  }
};

bool readCurve(const Reader& r, const char* sig, Curve& c) {
  size_t o, s;
  if (!r.tag(sig, o, s) || s < 12) return false;
  if (std::memcmp(r.d + o, "curv", 4) == 0) {
    const uint32_t n = r.u32(o + 8);
    if (n == 0) { c.gamma = 1.0; return true; }
    if (n == 1) { if (s < 14) return false; c.gamma = r.u16(o + 12) / 256.0; return c.gamma > 0.05 && c.gamma < 20; }
    if (n > 65536 || !r.has(o + 12, size_t(n) * 2)) return false;
    c.table.resize(n);
    for (uint32_t i = 0; i < n; ++i) c.table[i] = r.u16(o + 12 + 2 * size_t(i)) / 65535.0f;
    return true;
  }
  if (std::memcmp(r.d + o, "para", 4) == 0) {
    const uint32_t type = r.u16(o + 8);
    static const int counts[] = {1, 3, 4, 5, 7};
    if (type > 4 || !r.has(o + 12, size_t(counts[type]) * 4)) return false;
    c.paraType = static_cast<int>(type);
    for (int i = 0; i < counts[type]; ++i) c.p[i] = r.s15(o + 12 + 4 * size_t(i));
    return c.p[0] > 0.05 && c.p[0] < 20;
  }
  return false;
}

// 3x3 inverse (row-major); false if singular.
bool invert3(const double m[9], double out[9]) {
  const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
  const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
  if (std::fabs(det) < 1e-9) return false;
  const double k = 1.0 / det;
  out[0] = (e * i - f * h) * k; out[1] = (c * h - b * i) * k; out[2] = (b * f - c * e) * k;
  out[3] = (f * g - d * i) * k; out[4] = (a * i - c * g) * k; out[5] = (c * d - a * f) * k;
  out[6] = (d * h - e * g) * k; out[7] = (b * g - a * h) * k; out[8] = (a * e - b * d) * k;
  return true;
}

constexpr double kSrgb[3][3] = {{0.43607, 0.22249, 0.01392}, {0.38515, 0.71687, 0.09708}, {0.14307, 0.06061, 0.71410}};
constexpr double kP3[3][3] = {{0.51512, 0.24120, -0.00105}, {0.29198, 0.69225, 0.04189}, {0.15710, 0.06657, 0.78407}};

bool near(const double a[3], const double b[3], double tol) {
  return std::fabs(a[0] - b[0]) < tol && std::fabs(a[1] - b[1]) < tol && std::fabs(a[2] - b[2]) < tol;
}

}  // namespace

IccInput parseIccProfile(const uint8_t* data, size_t size) {
  IccInput out;
  out.kind = IccInput::Kind::Unsupported;
  if (!data || size < 132 || size > (16u << 20)) return out;
  const Reader r{data, size};
  if (std::memcmp(data + 36, "acsp", 4) != 0 || std::memcmp(data + 16, "RGB ", 4) != 0 || std::memcmp(data + 20, "XYZ ", 4) != 0) return out;

  double col[3][3];
  if (!readXyz(r, "rXYZ", col[0]) || !readXyz(r, "gXYZ", col[1]) || !readXyz(r, "bXYZ", col[2])) return out;  // LUT based
  Curve curves[3];
  if (!readCurve(r, "rTRC", curves[0]) || !readCurve(r, "gTRC", curves[1]) || !readCurve(r, "bTRC", curves[2])) return out;

  // Is the transfer curve the sRGB one (on the red curve; all three are checked below)?
  auto isSrgbCurve = [](const Curve& c) {
    for (double x : {0.05, 0.2, 0.4, 0.6, 0.8, 0.95})
      if (std::fabs(c.eval(x) - srgbToLinear(static_cast<float>(x))) > 0.012) return false;
    return true;
  };
  const bool srgbTrc = isSrgbCurve(curves[0]) && isSrgbCurve(curves[1]) && isSrgbCurve(curves[2]);
  bool isSrgbPrim = true, isP3Prim = true;
  for (int i = 0; i < 3; ++i) { isSrgbPrim = isSrgbPrim && near(col[i], kSrgb[i], 0.004); isP3Prim = isP3Prim && near(col[i], kP3[i], 0.004); }
  if (srgbTrc && isSrgbPrim) { out.kind = IccInput::Kind::Srgb; return out; }
  if (srgbTrc && isP3Prim) { out.kind = IccInput::Kind::DisplayP3; return out; }

  // General matrix profile: linear device RGB -> XYZ(D50) -> linear sRGB.
  const double toXyz[9] = {col[0][0], col[1][0], col[2][0], col[0][1], col[1][1], col[2][1], col[0][2], col[1][2], col[2][2]};
  const double srgbToXyz[9] = {kSrgb[0][0], kSrgb[1][0], kSrgb[2][0], kSrgb[0][1], kSrgb[1][1], kSrgb[2][1], kSrgb[0][2], kSrgb[1][2], kSrgb[2][2]};
  double inv[9];
  if (!invert3(srgbToXyz, inv)) return out;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) {
      double v = 0;
      for (int k = 0; k < 3; ++k) v += inv[i * 3 + k] * toXyz[k * 3 + j];
      out.toSrgb[i * 3 + j] = static_cast<float>(v);
    }
  for (int c = 0; c < 3; ++c)
    for (int v = 0; v < 256; ++v) out.lut[c][v] = static_cast<float>(curves[c].eval(v / 255.0));
  out.kind = IccInput::Kind::Matrix;
  return out;
}

void convertToSrgb(const IccInput& pr, uint8_t* rgba, int width, int height, size_t stride) {
  if (pr.kind != IccInput::Kind::Matrix) return;
  // Encode with a 4096-entry table: linear [0,1] -> sRGB 8-bit.
  static const std::vector<uint8_t> enc = [] {
    std::vector<uint8_t> t(4097);
    for (int i = 0; i <= 4096; ++i) t[i] = static_cast<uint8_t>(std::lround(std::clamp(linearToSrgb(i / 4096.0f), 0.0f, 1.0f) * 255.0f));
    return t;
  }();
  for (int y = 0; y < height; ++y) {
    uint8_t* p = rgba + static_cast<size_t>(y) * stride;
    for (int x = 0; x < width; ++x, p += 4) {
      const float r = pr.lut[0][p[0]], g = pr.lut[1][p[1]], b = pr.lut[2][p[2]];
      for (int c = 0; c < 3; ++c) {
        const float v = pr.toSrgb[c * 3] * r + pr.toSrgb[c * 3 + 1] * g + pr.toSrgb[c * 3 + 2] * b;
        p[c] = enc[static_cast<int>(std::clamp(v, 0.0f, 1.0f) * 4096.0f + 0.5f)];
      }
    }
  }
}

}  // namespace lightspot
