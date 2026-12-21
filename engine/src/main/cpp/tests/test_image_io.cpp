#include "image-io/image_io.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;

static bool samePixels(const Image& a, const Image& b) {
  if (a.width() != b.width() || a.height() != b.height()) return false;
  for (int y = 0; y < a.height(); ++y)
    if (std::memcmp(a.row<uint8_t>(y), b.row<uint8_t>(y), static_cast<size_t>(a.width()) * 4) != 0) return false;
  return true;
}

TEST(ppm_roundtrip) {
  auto src = makeRgba8(13, 7);
  auto enc = encodeImage(*src, ImageFormat::Ppm);
  EXPECT(enc.ok());
  EXPECT(sniffFormat(enc.value().data(), enc.value().size()) == ImageFormat::Ppm);
  auto dec = decodeImage(enc.value().data(), enc.value().size());
  EXPECT(dec.ok());
  EXPECT(samePixels(*src, *dec.value()));
}

TEST(decoders_survive_hostile_input) {
  const std::vector<std::string> inputs = {
      "P6\n99999 99999\n255\nxx", "P6\n-3 4\n255\n", "P6\n2 2\n255\nshort", "P6", "P6\n2 2\n65535\n",
      "\x89PNG\r\n\x1a\n garbage", "\xFF\xD8\xFF\xE0 garbage", "not an image at all", ""};
  for (const auto& s : inputs) {
    auto r = decodeImage(reinterpret_cast<const uint8_t*>(s.data()), s.size());
    EXPECT(!r.ok());
  }
  EXPECT(!decodeImage(nullptr, 0).ok());
  // Every prefix of a valid file must fail cleanly or succeed, never crash.
  auto src = makeRgba8(9, 9);
  for (ImageFormat f : {ImageFormat::Ppm, ImageFormat::Png, ImageFormat::Jpeg}) {
    if (!isFormatSupported(f)) continue;
    auto enc = encodeImage(*src, f).take();
    for (size_t n = 0; n < enc.size(); n += 1) decodeImage(enc.data(), n);
  }
}

TEST(float_images_encode_via_display_conversion) {
  auto w = solid(4, 4, 0.2140f, 0.2140f, 0.2140f);  // sRGB 128
  auto enc = encodeImage(*w, ImageFormat::Ppm).take();
  auto dec = decodeImage(enc.data(), enc.size()).take();
  EXPECT_NEAR(dec->row<uint8_t>(0)[0], 128, 1);
}

TEST(png_roundtrip_is_lossless) {
  if (!isFormatSupported(ImageFormat::Png)) { std::printf("    (PNG not built, skipped)\n"); return; }
  auto src = makeRgba8(31, 17);
  src->row<uint8_t>(3)[3] = 100;  // non-opaque alpha survives
  auto enc = encodeImage(*src, ImageFormat::Png).take();
  EXPECT(sniffFormat(enc.data(), enc.size()) == ImageFormat::Png);
  auto dec = decodeImage(enc.data(), enc.size());
  EXPECT(dec.ok() && samePixels(*src, *dec.value()));
}

// Splices an EXIF APP1 segment carrying `orientation` right after SOI.
static std::vector<uint8_t> withExifOrientation(const std::vector<uint8_t>& jpeg, int orientation, bool littleEndian) {
  std::vector<uint8_t> tiff;
  auto u16 = [&](int v) { if (littleEndian) { tiff.push_back(v & 255); tiff.push_back(v >> 8); } else { tiff.push_back(v >> 8); tiff.push_back(v & 255); } };
  auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) tiff.push_back(littleEndian ? (v >> (8 * i)) & 255 : (v >> (24 - 8 * i)) & 255); };
  tiff.push_back(littleEndian ? 'I' : 'M'); tiff.push_back(littleEndian ? 'I' : 'M');
  u16(42); u32(8);
  u16(1);                                // one IFD entry
  u16(0x0112); u16(3); u32(1); u16(orientation); u16(0);
  u32(0);
  std::vector<uint8_t> seg = {0xFF, 0xE1};
  const size_t len = 2 + 6 + tiff.size();
  seg.push_back(len >> 8); seg.push_back(len & 255);
  for (char c : std::string("Exif\0\0", 6)) seg.push_back(c);
  seg.insert(seg.end(), tiff.begin(), tiff.end());
  std::vector<uint8_t> out(jpeg.begin(), jpeg.begin() + 2);
  out.insert(out.end(), seg.begin(), seg.end());
  out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
  return out;
}

TEST(jpeg_roundtrip_and_exif_orientation) {
  if (!isFormatSupported(ImageFormat::Jpeg)) { std::printf("    (JPEG not built, skipped)\n"); return; }
  auto src = Image::create(32, 24, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 24; ++y) for (int x = 0; x < 32; ++x) {
    uint8_t* p = src->row<uint8_t>(y) + x * 4; p[0] = 200; p[1] = 100; p[2] = 50; p[3] = 255;
  }
  auto enc = encodeImage(*src, ImageFormat::Jpeg, 95).take();
  EXPECT(sniffFormat(enc.data(), enc.size()) == ImageFormat::Jpeg);
  EXPECT_EQ(readJpegExifOrientation(enc.data(), enc.size()), 1);
  auto dec = decodeImage(enc.data(), enc.size()).take();
  EXPECT_EQ(dec->orientation(), 1);
  EXPECT_NEAR(dec->row<uint8_t>(5)[5 * 4], 200, 4);
  EXPECT_NEAR(dec->row<uint8_t>(5)[5 * 4 + 2], 50, 4);

  for (bool le : {true, false}) {
    auto tagged = withExifOrientation(enc, 6, le);
    EXPECT_EQ(readJpegExifOrientation(tagged.data(), tagged.size()), 6);
    auto d = decodeImage(tagged.data(), tagged.size()).take();
    EXPECT_EQ(d->orientation(), 6);
    EXPECT_EQ(d->width(), 32);
  }
  auto bad = withExifOrientation(enc, 9, true);  // out of range -> upright
  EXPECT_EQ(readJpegExifOrientation(bad.data(), bad.size()), 1);
  // Truncated EXIF must not read out of bounds.
  for (size_t n = 2; n < 60; ++n) readJpegExifOrientation(withExifOrientation(enc, 6, true).data(), n);
}

// ---- found with real files

#include "test_image_files.h"

TEST(sixteen_bit_pngs_without_colour_information_are_read_as_srgb) {
  if (!isFormatSupported(ImageFormat::Png)) return;
  // libpng's simplified API takes such samples for linear light and brightens them (83 became 153); every other reader
  // takes them as sRGB. 0x5555 / 0x8080 / 0xC0C0 are 85 / 128 / 192 in 8 bits.
  auto img = decodeImage(kPng16Untagged, sizeof kPng16Untagged);
  EXPECT(img.ok());
  if (!img) return;
  const uint8_t* p = img.value()->row<uint8_t>(1) + 4;
  EXPECT(std::abs(int(p[0]) - 85) <= 1); EXPECT(std::abs(int(p[1]) - 128) <= 1); EXPECT(std::abs(int(p[2]) - 192) <= 1);
  EXPECT_EQ(int(p[3]), 255);
  auto gray = decodeImage(kPng16GrayUntagged, sizeof kPng16GrayUntagged);
  EXPECT(gray.ok());
  if (gray) { const uint8_t* g = gray.value()->row<uint8_t>(2); EXPECT(std::abs(int(g[0]) - 85) <= 1); EXPECT_EQ(int(g[0]), int(g[1])); EXPECT_EQ(int(g[1]), int(g[2])); }
  // With an sRGB chunk libpng's own conversion is right and is still used.
  auto tagged = decodeImage(kPng16Srgb, sizeof kPng16Srgb);
  EXPECT(tagged.ok());
  if (tagged) { const uint8_t* t = tagged.value()->row<uint8_t>(1) + 4; EXPECT(std::abs(int(t[0]) - 85) <= 2); EXPECT(std::abs(int(t[2]) - 192) <= 2); }
}

TEST(cmyk_jpegs_decode_to_rgb) {
  if (!isFormatSupported(ImageFormat::Jpeg)) return;
  struct Case { const unsigned char* data; size_t size; int r, g, b; const char* name; };
  const Case cases[] = {{kCmykJpegWhite, sizeof kCmykJpegWhite, 255, 255, 255, "white"}, {kCmykJpegCyan, sizeof kCmykJpegCyan, 0, 255, 255, "cyan"},
                        {kCmykJpegBlack, sizeof kCmykJpegBlack, 0, 0, 0, "black"},
                        // C 0, M 50%, Y 100%, K 25%: R = 255 * 0.75, G = 255 * 0.5 * 0.75, B = 0
                        {kCmykJpegMid, sizeof kCmykJpegMid, 191, 96, 0, "mixed"}};
  for (const Case& c : cases) {
    auto img = decodeImage(c.data, c.size);
    EXPECT(img.ok());
    if (!img) { std::printf("    %s: %s\n", c.name, img.error().message.c_str()); continue; }
    const uint8_t* p = img.value()->row<uint8_t>(4) + 16;
    if (std::abs(int(p[0]) - c.r) > 4 || std::abs(int(p[1]) - c.g) > 4 || std::abs(int(p[2]) - c.b) > 4)
      std::printf("    %s: got (%d,%d,%d), want (%d,%d,%d)\n", c.name, p[0], p[1], p[2], c.r, c.g, c.b);
    EXPECT(std::abs(int(p[0]) - c.r) <= 4 && std::abs(int(p[1]) - c.g) <= 4 && std::abs(int(p[2]) - c.b) <= 4);
  }
}
