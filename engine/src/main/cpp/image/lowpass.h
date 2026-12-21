// Whole-image low-frequency layers for operations with a very large blur radius.
//
// A Gaussian of sigma = 1.5% of the long edge has a reach of hundreds of pixels, so a tile that must compute it
// locally needs a huge margin. Instead such operations ask for a *plane*: the image (encoded luma, or encoded
// RGB) is averaged down in blocks of `factor` pixels, blurred at that reduced size, and sampled back with
// bilinear interpolation. The plane is defined from the whole image, so the exporter computes it once in a
// streaming pass and every tile then reads it without any margin. Whole-image rendering builds the same plane
// from its own pixels, which keeps "tiled export == whole render" exact.
//
// factor = max(1, sigma / 2): for small sigma it is 1 and the plane is the ordinary full-resolution blur.
#pragma once

#include <cmath>
#include <optional>
#include <vector>

#include "image/image.h"

namespace lightspot {

// Luma / Rgb: sRGB-encoded luma (1 channel) or encoded R, G, B (3 channels), block-averaged then blurred.
// DarkChannel: the dark channel of the image for dehazing (1 channel): per block the minimum over pixels of
//   min(R, G, B) in linear light, dilated by one block and lightly smoothed. It also yields the atmospheric light
//   (LowPassPlane::aux) and a haze index; `sigma` is the patch size that sets the block size.
// Highlight: how far each pixel's encoded luma exceeds PlaneRequest::param (a threshold in 0..1), rescaled to 0..1, averaged
//   and blurred: the light that bleeds around bright areas (halation, bloom).
enum class PlaneSource { Luma, Rgb, DarkChannel, Highlight };

struct PlaneRequest {
  PlaneSource source = PlaneSource::Luma;
  float sigma = 0;  // Gaussian sigma in full-resolution pixels
  float param = 0;  // source-specific (Highlight: the luma threshold)
  int channels() const { return source == PlaneSource::Rgb ? 3 : 1; }
};

struct LowPassPlane {
  int fullW = 0, fullH = 0;  // size of the image the plane describes
  int factor = 1;            // block size of the reduced grid
  int rw = 0, rh = 0;        // reduced grid size
  int channels = 0;
  std::vector<float> data;   // planar: channel c is data[c * rw * rh ...]
  // DarkChannel planes: aux[0..2] = atmospheric light (linear R, G, B: mean colour of the haziest 0.1% of the image),
  // aux[3] = mean dark channel (a haze index: near 0 for a clear picture, large for a hazy one).
  float aux[4] = {0, 0, 0, 0};

  // Bilinear sample of channel c at full-resolution pixel (x, y).
  float at(int x, int y, int c) const {
    const float u = (x + 0.5f) / factor - 0.5f, v = (y + 0.5f) / factor - 0.5f;
    const int i0 = static_cast<int>(std::floor(u)), j0 = static_cast<int>(std::floor(v));
    const float fx = u - i0, fy = v - j0;
    const int i1 = i0 + 1 < rw ? (i0 + 1 < 0 ? 0 : i0 + 1) : rw - 1, j1 = j0 + 1 < rh ? (j0 + 1 < 0 ? 0 : j0 + 1) : rh - 1;
    const int a = i0 < 0 ? 0 : (i0 >= rw ? rw - 1 : i0), b = j0 < 0 ? 0 : (j0 >= rh ? rh - 1 : j0);
    const float* p = data.data() + static_cast<size_t>(c) * rw * rh;
    const float top = p[static_cast<size_t>(b) * rw + a] + (p[static_cast<size_t>(b) * rw + i1] - p[static_cast<size_t>(b) * rw + a]) * fx;
    const float bot = p[static_cast<size_t>(j1) * rw + a] + (p[static_cast<size_t>(j1) * rw + i1] - p[static_cast<size_t>(j1) * rw + a]) * fx;
    return top + (bot - top) * fy;
  }
};

// The planes of one stage (indexed through Frame::planeBase).
struct LowPassSet {
  std::vector<LowPassPlane> planes;
};

// Builds a plane from pieces of the image delivered in any order (each pixel exactly once).
class LowPassBuilder {
 public:
  LowPassBuilder(const PlaneRequest& req, int fullW, int fullH);
  // `tile` is the working-format region whose top-left corner is (x0, y0) of the full image.
  void add(const Image& tile, int x0, int y0);
  LowPassPlane finish();

 private:
  LowPassPlane finishDark();
  PlaneRequest req_;
  int fullW_, fullH_, factor_, rw_, rh_;
  std::vector<double> sums_;  // interleaved per cell: rw * rh * channels (DarkChannel: linear R, G, B sums)
  std::vector<float> mins_;   // DarkChannel: per-cell minimum of min(R, G, B)
};

// The plane of a whole image.
LowPassPlane buildLowPass(const Image& whole, const PlaneRequest& req);

// What an operation calls: the frame's precomputed plane number `slot` when the tiled exporter supplied one,
// otherwise a plane built from `in` (which is then the whole image) and kept in `storage`.
const LowPassPlane& acquirePlane(const Frame& frame, int slot, const Image& in, const PlaneRequest& req,
                                 std::optional<LowPassPlane>& storage);

}  // namespace lightspot
