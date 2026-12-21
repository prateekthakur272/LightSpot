#pragma once

#include "image/image.h"
#include "image/rect.h"

namespace lightspot {

// Lossless pixel transform: flips are applied first (H then V), then rotation
// by quarterTurnsCW * 90 degrees clockwise. Works on any pixel format.
struct QuarterTransform {
  int quarterTurnsCW = 0;
  bool flipH = false;
  bool flipV = false;
  bool isIdentity() const { return (quarterTurnsCW & 3) == 0 && !flipH && !flipV; }
};

// Output size for an input of the given size.
void quarterOutputSize(const QuarterTransform& t, int inW, int inH, int& outW, int& outH);
// The input rectangle that maps exactly onto `out` (an axis-aligned bijection).
Rect quarterInputRect(const QuarterTransform& t, const Rect& out, int inW, int inH);

// The transform that makes an image with the given EXIF orientation (1..8) upright.
QuarterTransform exifTransform(int exifOrientation);

Result<MutableImagePtr> applyQuarterTransform(const Image& in, const QuarterTransform& t);

// Integer pixel crop. The rectangle must lie inside the image.
Result<MutableImagePtr> cropPixels(const Image& in, int x, int y, int w, int h);

// Rotates by `degrees` (positive = clockwise) about the centre and zooms in so
// no empty corners appear (largest same-aspect inscribed rectangle).
// Output has the same dimensions as the input. Requires RGBA32F.
Result<MutableImagePtr> straighten(const Image& in, float degrees);

// Tile-aware straighten. `tile` holds the pixels of `tileRect` (inside a fullW x
// fullH image); the result covers `outRect`. straightenInputRect() gives the tile
// rectangle needed for a given output rectangle.
Result<MutableImagePtr> straightenRegion(const Image& tile, const Rect& tileRect, const Rect& outRect,
                                         int fullW, int fullH, float degrees);
Rect straightenInputRect(const Rect& out, int fullW, int fullH, float degrees);

}  // namespace lightspot
