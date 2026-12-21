#include "geometry/resample.h"
#include "geometry/transform.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static bool samePixel(const Image& a, int ax, int ay, const Image& b, int bx, int by) {
  return std::memcmp(a.row<uint8_t>(ay) + ax * 4, b.row<uint8_t>(by) + bx * 4, 4) == 0;
}

TEST(rotate_quarter_turn_maps_pixels) {
  auto src = makeRgba8(3, 2);  // W=3, H=2
  auto r = applyQuarterTransform(*src, {1, false, false}).take();
  EXPECT_EQ(r->width(), 2);
  EXPECT_EQ(r->height(), 3);
  // 90 deg CW: src(x, y) -> dst(H-1-y, x)
  for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 3; ++x) EXPECT(samePixel(*src, x, y, *r, 1 - y, x));
}

TEST(four_quarter_turns_is_identity) {
  auto src = makeRgba8(5, 3);
  ImagePtr cur = src;
  for (int i = 0; i < 4; ++i) cur = applyQuarterTransform(*cur, {1, false, false}).take();
  EXPECT(std::memcmp(cur->data(), src->data(), src->sizeBytes()) == 0);
}

TEST(flips_are_involutions) {
  auto src = makeRgba8(5, 3);
  for (auto t : {QuarterTransform{0, true, false}, QuarterTransform{0, false, true}}) {
    auto once = applyQuarterTransform(*src, t).take();
    auto twice = applyQuarterTransform(*once, t).take();
    EXPECT(std::memcmp(twice->data(), src->data(), src->sizeBytes()) == 0);
    EXPECT(std::memcmp(once->data(), src->data(), src->sizeBytes()) != 0);
  }
}

TEST(exif_orientations_match_definition) {
  auto src = makeRgba8(4, 3);  // W=4, H=3
  const int W = 4, H = 3;
  // Where does source pixel (x, y) land for each EXIF orientation? (per EXIF spec)
  auto dest = [&](int o, int x, int y, int& dx, int& dy) {
    switch (o) {
      case 1: dx = x; dy = y; break;
      case 2: dx = W - 1 - x; dy = y; break;
      case 3: dx = W - 1 - x; dy = H - 1 - y; break;
      case 4: dx = x; dy = H - 1 - y; break;
      case 5: dx = y; dy = x; break;                       // transpose
      case 6: dx = H - 1 - y; dy = x; break;               // 90 CW
      case 7: dx = H - 1 - y; dy = W - 1 - x; break;       // transverse
      default: dx = y; dy = W - 1 - x; break;              // 8: 90 CCW
    }
  };
  for (int o = 1; o <= 8; ++o) {
    auto out = applyQuarterTransform(*src, exifTransform(o)).take();
    bool ok = true;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        int dx, dy;
        dest(o, x, y, dx, dy);
        ok = ok && samePixel(*src, x, y, *out, dx, dy);
      }
    if (!ok) std::printf("    orientation %d wrong\n", o);
    EXPECT(ok);
  }
}

TEST(crop_extracts_region_and_validates) {
  auto src = makeRgba8(8, 6);
  auto c = cropPixels(*src, 2, 1, 4, 3).take();
  EXPECT_EQ(c->width(), 4);
  EXPECT_EQ(c->height(), 3);
  EXPECT(samePixel(*c, 0, 0, *src, 2, 1));
  EXPECT(samePixel(*c, 3, 2, *src, 5, 3));
  EXPECT(!cropPixels(*src, 6, 0, 4, 3).ok());
  EXPECT(!cropPixels(*src, -1, 0, 2, 2).ok());
  EXPECT(!cropPixels(*src, 0, 0, 0, 2).ok());
}

TEST(resize_preserves_constant_and_mean) {
  auto flat = solid(37, 23, 0.3f, 0.6f, 0.9f);
  for (auto [w, h] : {std::pair{10, 7}, {37, 23}, {100, 80}, {1, 1}}) {
    auto out = resize(*flat, w, h).take();
    EXPECT_EQ(out->width(), w);
    bool ok = true;
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const float* p = px(*out, x, y);
        ok = ok && std::fabs(p[0] - 0.3f) < 1e-4f && std::fabs(p[1] - 0.6f) < 1e-4f && std::fabs(p[2] - 0.9f) < 1e-4f && std::fabs(p[3] - 1) < 1e-4f;
      }
    EXPECT(ok);
  }
  // 2x box reduction of a checkerboard averages to the mean.
  auto checker = makeWorking(8, 8, [](int x, int y, float* p) { p[0] = p[1] = p[2] = ((x + y) & 1) ? 1.0f : 0.0f; });
  auto half = resize(*checker, 4, 4).take();
  EXPECT_NEAR(px(*half, 1, 1)[0], 0.5, 0.05);
}

TEST(resize_ignores_transparent_pixel_colour) {
  auto img = makeWorking(2, 1, [](int x, int, float* p) {
    if (x == 0) { p[0] = 1; p[1] = 0; p[2] = 0; p[3] = 1; }
    else { p[0] = 0; p[1] = 0; p[2] = 1; p[3] = 0; }  // fully transparent blue
  });
  auto out = resize(*img, 1, 1).take();
  EXPECT_NEAR(px(*out, 0, 0)[0], 1.0, 1e-4);  // colour is not polluted by blue
  EXPECT_NEAR(px(*out, 0, 0)[2], 0.0, 1e-4);
  EXPECT_NEAR(px(*out, 0, 0)[3], 0.5, 1e-4);
}

TEST(straighten_zero_is_identity_and_direction_is_clockwise) {
  auto ramp = makeWorking(64, 48, [](int x, int, float* p) { p[0] = p[1] = p[2] = x / 63.0f; });
  auto same = straighten(*ramp, 0).take();
  bool ok = true;
  for (int x = 0; x < 64; ++x) ok = ok && std::fabs(px(*same, x, 10)[0] - px(*ramp, x, 10)[0]) < 1e-5f;
  EXPECT(ok);

  // Clockwise rotation moves content at the top to the right, so the top-centre
  // pixel shows what was left of centre (darker) and the bottom-centre brighter.
  auto cw = straighten(*ramp, 10).take();
  EXPECT(px(*cw, 32, 2)[0] < px(*cw, 32, 45)[0]);
  auto ccw = straighten(*ramp, -10).take();
  EXPECT(px(*ccw, 32, 2)[0] > px(*ccw, 32, 45)[0]);
}

TEST(straighten_zoom_hides_empty_corners) {
  // (Tiny angles are excluded: there the rotated edge hugs the border and
  // legitimately blends with it along a stretch of pixels.)
  // 1-px black frame. The inscribed rectangle touches the source edge exactly at
  // the four output corners, so only a handful of corner pixels may see the frame;
  // without the auto-zoom, whole corner triangles would.
  const int W = 80, H = 50;
  auto img = makeWorking(W, H, [&](int x, int y, float* p) {
    p[0] = p[1] = p[2] = (x == 0 || y == 0 || x == W - 1 || y == H - 1) ? 0.0f : 1.0f;
  });
  for (float angle : {-30.0f, -12.0f, 12.5f, 20.0f, 44.0f}) {
    auto out = straighten(*img, angle).take();
    int dark = 0;
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) dark += px(*out, x, y)[0] < 0.5f;
    if (dark > 12) std::printf("    angle %g: %d dark pixels\n", angle, dark);
    EXPECT(dark <= 12);
  }
}

TEST(resize_to_working_matches_convert_then_resize) {
  auto src = makeRgba8(41, 29);
  auto direct = resizeToWorking(*src, 13, 9).take();
  auto viaFloat = resize(*toWorking(*src).take(), 13, 9).take();
  EXPECT(direct->colorSpace() == ColorSpace::LinearSRGB);
  float maxDiff = 0;
  for (int y = 0; y < 9; ++y) for (int x = 0; x < 13; ++x) for (int c = 0; c < 4; ++c)
    maxDiff = std::max(maxDiff, std::fabs(px(*direct, x, y)[c] - px(*viaFloat, x, y)[c]));
  EXPECT(maxDiff < 1e-6f);
  EXPECT(!resize(*src, 10, 10).ok());  // plain resize still insists on float input
}
