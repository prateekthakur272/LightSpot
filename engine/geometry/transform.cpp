#include "geometry/transform.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "base/parallel.h"

namespace lightspot {

QuarterTransform exifTransform(int o) {
  switch (o) {
    case 2: return {0, true, false};
    case 3: return {2, false, false};
    case 4: return {2, true, false};   // vertical mirror == flipH + 180
    case 5: return {3, true, false};   // transpose
    case 6: return {1, false, false};
    case 7: return {1, true, false};   // transverse
    case 8: return {3, false, false};
    default: return {};
  }
}

namespace {
// Source coordinates for destination pixel (xo, yo): flips first, then rotation.
inline void quarterMap(const QuarterTransform& t, int turns, int W, int H, int xo, int yo, int& sx, int& sy) {
  int fx, fy;  // coordinates in the flipped image
  switch (turns) {
    case 0: fx = xo; fy = yo; break;
    case 1: fx = yo; fy = H - 1 - xo; break;
    case 2: fx = W - 1 - xo; fy = H - 1 - yo; break;
    default: fx = W - 1 - yo; fy = xo; break;
  }
  sx = t.flipH ? W - 1 - fx : fx;
  sy = t.flipV ? H - 1 - fy : fy;
}
inline int normTurns(int t) { return ((t % 4) + 4) % 4; }
}  // namespace

void quarterOutputSize(const QuarterTransform& t, int inW, int inH, int& outW, int& outH) {
  const bool swap = (normTurns(t.quarterTurnsCW) & 1) != 0;
  outW = swap ? inH : inW;
  outH = swap ? inW : inH;
}

Rect quarterInputRect(const QuarterTransform& t, const Rect& out, int inW, int inH) {
  const int turns = normTurns(t.quarterTurnsCW);
  int ax, ay, bx, by;
  quarterMap(t, turns, inW, inH, out.x, out.y, ax, ay);
  quarterMap(t, turns, inW, inH, out.right() - 1, out.bottom() - 1, bx, by);
  const int x0 = std::min(ax, bx), y0 = std::min(ay, by);
  return {x0, y0, std::max(ax, bx) - x0 + 1, std::max(ay, by) - y0 + 1};
}

Result<MutableImagePtr> applyQuarterTransform(const Image& in, const QuarterTransform& t) {
  const int turns = normTurns(t.quarterTurnsCW);
  const int W = in.width(), H = in.height();
  int ow, oh;
  quarterOutputSize(t, W, H, ow, oh);
  auto outR = Image::create(ow, oh, in.format(), in.colorSpace(), in.alphaMode());
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());
  const size_t bpp = bytesPerPixel(in.format());

  parallelRows(out->height(), [&](int y0, int y1) {
    for (int yo = y0; yo < y1; ++yo) {
      uint8_t* d = out->row<uint8_t>(yo);
      for (int xo = 0; xo < out->width(); ++xo, d += bpp) {
        int sx, sy;
        quarterMap(t, turns, W, H, xo, yo, sx, sy);
        std::memcpy(d, in.row<uint8_t>(sy) + static_cast<size_t>(sx) * bpp, bpp);
      }
    }
  });
  return out;
}

Result<MutableImagePtr> cropPixels(const Image& in, int x, int y, int w, int h) {
  if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > in.width() || y + h > in.height())
    return makeError(ErrorCode::InvalidArgument, "crop rectangle outside image");
  auto outR = Image::create(w, h, in.format(), in.colorSpace(), in.alphaMode());
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  out->setOrientation(in.orientation());
  const size_t bpp = bytesPerPixel(in.format());
  for (int r = 0; r < h; ++r)
    std::memcpy(out->row<uint8_t>(r), in.row<uint8_t>(y + r) + static_cast<size_t>(x) * bpp, static_cast<size_t>(w) * bpp);
  return out;
}

namespace {

struct StraightenGeom {
  double c, s, zoom, cx, cy;
};
StraightenGeom straightenGeom(int W, int H, float degrees) {
  const double th = degrees * M_PI / 180.0;
  StraightenGeom g;
  g.c = std::cos(th);
  g.s = std::sin(th);
  // Smallest zoom for which the rotated frame still covers the output rectangle:
  // zoom = cos + sin * max(W/H, H/W).
  g.zoom = std::fabs(g.c) + std::fabs(g.s) * std::max(static_cast<double>(W) / H, static_cast<double>(H) / W);
  g.cx = W / 2.0;
  g.cy = H / 2.0;
  return g;
}
// Unclamped source coordinates (pixel-index space) for output pixel (x, y).
inline void straightenSource(const StraightenGeom& g, int x, int y, double& sx, double& sy) {
  const double px = (x + 0.5 - g.cx) / g.zoom, py = (y + 0.5 - g.cy) / g.zoom;
  // Content rotates clockwise on screen (y down), so sample with R(-theta).
  sx = g.c * px + g.s * py + g.cx - 0.5;
  sy = -g.s * px + g.c * py + g.cy - 0.5;
}

}  // namespace

Rect straightenInputRect(const Rect& out, int W, int H, float degrees) {
  const StraightenGeom g = straightenGeom(W, H, degrees);
  double minx = 1e30, maxx = -1e30, miny = 1e30, maxy = -1e30;
  for (int xn : {out.x, out.right() - 1})
    for (int yn : {out.y, out.bottom() - 1}) {  // the map is affine, so the corners bound the region
      double sx, sy;
      straightenSource(g, xn, yn, sx, sy);
      minx = std::min(minx, sx); maxx = std::max(maxx, sx);
      miny = std::min(miny, sy); maxy = std::max(maxy, sy);
    }
  const int x0 = std::clamp(static_cast<int>(std::floor(minx)), 0, W - 1);
  const int y0 = std::clamp(static_cast<int>(std::floor(miny)), 0, H - 1);
  const int x1 = std::clamp(static_cast<int>(std::floor(maxx)) + 1, 0, W - 1);
  const int y1 = std::clamp(static_cast<int>(std::floor(maxy)) + 1, 0, H - 1);
  return {x0, y0, std::max(x1, x0) - x0 + 1, std::max(y1, y0) - y0 + 1};
}

Result<MutableImagePtr> straightenRegion(const Image& tile, const Rect& tr, const Rect& outRect,
                                         int iw, int ih, float degrees) {
  if (tile.format() != PixelFormat::RGBA32F)
    return makeError(ErrorCode::UnsupportedFormat, "straighten requires RGBA32F input");
  if (tile.width() != tr.w || tile.height() != tr.h)
    return makeError(ErrorCode::InvalidArgument, "tile size does not match its rectangle");
  auto outR = Image::create(outRect.w, outRect.h, tile.format(), tile.colorSpace(), tile.alphaMode());
  if (!outR) return outR;
  MutableImagePtr out = outR.take();
  out->setOrientation(tile.orientation());
  const StraightenGeom g = straightenGeom(iw, ih, degrees);

  parallelRows(outRect.h, [&](int y0, int y1) {
    for (int y = y0; y < y1; ++y) {
      float* d = out->row<float>(y);
      for (int x = 0; x < outRect.w; ++x, d += 4) {
        double sx, sy;
        straightenSource(g, outRect.x + x, outRect.y + y, sx, sy);
        const double fx = std::clamp(sx, 0.0, iw - 1.0), fy = std::clamp(sy, 0.0, ih - 1.0);
        const int gx0 = static_cast<int>(fx), gy0 = static_cast<int>(fy);
        const int gx1 = std::min(gx0 + 1, iw - 1), gy1 = std::min(gy0 + 1, ih - 1);
        const float tx = static_cast<float>(fx - gx0), ty = static_cast<float>(fy - gy0);
        const float* p00 = tile.row<float>(gy0 - tr.y) + (gx0 - tr.x) * 4;
        const float* p10 = tile.row<float>(gy0 - tr.y) + (gx1 - tr.x) * 4;
        const float* p01 = tile.row<float>(gy1 - tr.y) + (gx0 - tr.x) * 4;
        const float* p11 = tile.row<float>(gy1 - tr.y) + (gx1 - tr.x) * 4;
        for (int k = 0; k < 4; ++k) {
          const float top = p00[k] + (p10[k] - p00[k]) * tx;
          const float bot = p01[k] + (p11[k] - p01[k]) * tx;
          d[k] = top + (bot - top) * ty;
        }
      }
    }
  });
  return out;
}

Result<MutableImagePtr> straighten(const Image& in, float degrees) {
  const Rect whole{0, 0, in.width(), in.height()};
  return straightenRegion(in, whole, whole, in.width(), in.height(), degrees);
}

}  // namespace lightspot
