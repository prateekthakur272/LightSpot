#include <filesystem>
#include <fstream>
#include <unistd.h>

#include <array>
#include <cstring>

#include "color/icc.h"
#include "image-io/exif.h"
#include "graph/renderer.h"
#include "image-io/image_io.h"
#include "image-io/row_sink.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;
namespace fs = std::filesystem;

static uint32_t be32(const std::vector<uint8_t>& b, size_t o) { return (uint32_t(b[o]) << 24) | (uint32_t(b[o + 1]) << 16) | (uint32_t(b[o + 2]) << 8) | b[o + 3]; }
static double s15(const std::vector<uint8_t>& b, size_t o) { return int32_t(be32(b, o)) / 65536.0; }

static size_t findTag(const std::vector<uint8_t>& p, const char* sig, size_t* size = nullptr) {
  const uint32_t n = be32(p, 128);
  for (uint32_t i = 0; i < n; ++i) {
    const size_t e = 132 + 12 * i;
    if (std::memcmp(&p[e], sig, 4) == 0) { if (size) *size = be32(p, e + 8); return be32(p, e + 4); }
  }
  return 0;
}

TEST(icc_profiles_are_structurally_valid_and_describe_the_right_primaries) {
  for (ColorSpace cs : {ColorSpace::SRGB, ColorSpace::DisplayP3}) {
    const auto& p = iccProfileFor(cs);
    EXPECT(p.size() > 128 && p.size() < 8192);
    EXPECT_EQ(be32(p, 0), uint32_t(p.size()));                    // declared size is the real size
    EXPECT(std::memcmp(&p[36], "acsp", 4) == 0);
    EXPECT(std::memcmp(&p[12], "mntr", 4) == 0 && std::memcmp(&p[16], "RGB ", 4) == 0 && std::memcmp(&p[20], "XYZ ", 4) == 0);
    for (uint32_t i = 0; i < be32(p, 128); ++i) {                  // every tag lies inside the file, 4-byte aligned
      const size_t e = 132 + 12 * i;
      EXPECT(be32(p, e + 4) % 4 == 0);
      EXPECT(size_t(be32(p, e + 4)) + be32(p, e + 8) <= p.size());
    }
    // The three colorants add up to the D50 white point, as they must for a matrix profile.
    double sum[3] = {0, 0, 0};
    for (const char* sig : {"rXYZ", "gXYZ", "bXYZ"}) {
      const size_t o = findTag(p, sig);
      EXPECT(o != 0);
      for (int k = 0; k < 3; ++k) sum[k] += s15(p, o + 8 + 4 * k);
    }
    EXPECT_NEAR(sum[0], 0.9642, 2e-3);
    EXPECT_NEAR(sum[1], 1.0, 2e-3);
    EXPECT_NEAR(sum[2], 0.8249, 2e-3);
    // Tone curve: 1024 samples, monotone, ends at 0 and 1, and matches the sRGB function.
    size_t trcSize = 0;
    const size_t trc = findTag(p, "rTRC", &trcSize);
    EXPECT_EQ(be32(p, trc + 8), 1024u);
    EXPECT_EQ(findTag(p, "gTRC"), trc);                            // shared with red
    uint32_t prev = 0;
    for (int i = 0; i < 1024; ++i) {
      const uint32_t v = (p[trc + 12 + 2 * i] << 8) | p[trc + 13 + 2 * i];
      EXPECT(v >= prev);
      prev = v;
    }
    EXPECT_EQ(prev, 65535u);
    const uint32_t mid = (p[trc + 12 + 2 * 512] << 8) | p[trc + 13 + 2 * 512];
    EXPECT_NEAR(mid / 65535.0, srgbToLinear(512.0f / 1023), 1e-3);
  }
  EXPECT(iccProfileFor(ColorSpace::LinearSRGB).empty());
  EXPECT(iccProfileFor(ColorSpace::SRGB) != iccProfileFor(ColorSpace::DisplayP3));
  EXPECT(&iccProfileFor(ColorSpace::SRGB) == &iccProfileFor(ColorSpace::SRGB));
  // P3 is wider: its red colorant has a larger X than sRGB's.
  EXPECT(s15(iccProfileFor(ColorSpace::DisplayP3), findTag(iccProfileFor(ColorSpace::DisplayP3), "rXYZ") + 8) >
         s15(iccProfileFor(ColorSpace::SRGB), findTag(iccProfileFor(ColorSpace::SRGB), "rXYZ") + 8));
}

TEST(display_p3_export_embeds_the_profile) {
  auto img = Image::create(64, 48, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 48; ++y) for (int x = 0; x < 64; ++x) { uint8_t* p = img->row<uint8_t>(y) + x * 4; p[0] = 200; p[1] = 60; p[2] = 40; p[3] = 255; }
  Renderer r;
  EditDocument doc;
  auto read = [](const std::string& path) { std::ifstream f(path, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); };
  const std::string base = (fs::temp_directory_path() / ("lightspot_icc_" + std::to_string(::getpid()))).string();

  for (auto [fmt, ext, marker] : {std::tuple{ImageFormat::Jpeg, ".jpg", "ICC_PROFILE"}, std::tuple{ImageFormat::Png, ".png", "iCCP"}}) {
    if (!isFormatSupported(fmt)) continue;
    ExportOptions p3; p3.outputSpace = ColorSpace::DisplayP3;
    auto sink = createFileSink(base + "_p3" + ext, fmt).take();
    EXPECT(r.exportTiled(ImagePtr(img), doc, *sink, p3).ok());
    const std::string bytes = read(base + "_p3" + ext);
    EXPECT(bytes.find(marker) != std::string::npos);
    // The profile survives and decodes back to the same pixel size.
    EXPECT(decodeImage(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()).ok());

    auto plain = createFileSink(base + "_srgb" + ext, fmt).take();
    EXPECT(r.exportTiled(ImagePtr(img), doc, *plain, {}).ok());
    EXPECT(bytes.size() > read(base + "_srgb" + ext).size());   // the P3 file carries ~3 KB more
    fs::remove(base + "_p3" + ext); fs::remove(base + "_srgb" + ext);
  }
  // PPM cannot carry a profile and must say so rather than silently mislabel the colours.
  auto ppm = createFileSink(base + ".ppm", ImageFormat::Ppm).take();
  EXPECT(!ppm->begin(4, 4, ColorSpace::DisplayP3).ok());
  ppm->abort();
}

// ---- input profiles

static const double kAdobeR[3] = {0.60974, 0.31111, 0.01947}, kAdobeG[3] = {0.20528, 0.62567, 0.06087}, kAdobeB[3] = {0.14919, 0.06322, 0.74457};

static std::vector<uint8_t> adobeRgb() { return makeMatrixProfile("Adobe RGB (1998)", kAdobeR, kAdobeG, kAdobeB, 2.19921875); }

// Inserts a profile into a JPEG as APP2 "ICC_PROFILE" segments (split like real encoders do).
static std::vector<uint8_t> jpegWithIcc(const std::vector<uint8_t>& jpeg, const std::vector<uint8_t>& icc, size_t chunk = 60000) {
  std::vector<uint8_t> out(jpeg.begin(), jpeg.begin() + 2);
  const size_t count = (icc.size() + chunk - 1) / chunk;
  for (size_t i = 0; i < count; ++i) {
    const size_t n = std::min(chunk, icc.size() - i * chunk), len = n + 16;
    out.push_back(0xFF); out.push_back(0xE2); out.push_back(len >> 8); out.push_back(len & 255);
    for (char c : std::string("ICC_PROFILE", 12)) out.push_back(uint8_t(c));
    out.push_back(uint8_t(i + 1)); out.push_back(uint8_t(count));
    out.insert(out.end(), icc.begin() + i * chunk, icc.begin() + i * chunk + n);
  }
  out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
  return out;
}

static MutableImagePtr flat(int w, int h, uint8_t r, uint8_t g, uint8_t b) {
  auto img = Image::create(w, h, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { uint8_t* p = img->row<uint8_t>(y) + x * 4; p[0] = r; p[1] = g; p[2] = b; p[3] = 255; }
  return img;
}

TEST(icc_parse_classifies_profiles) {
  using Kind = IccInput::Kind;
  EXPECT(parseIccProfile(iccProfileFor(ColorSpace::SRGB).data(), iccProfileFor(ColorSpace::SRGB).size()).kind == Kind::Srgb);
  EXPECT(parseIccProfile(iccProfileFor(ColorSpace::DisplayP3).data(), iccProfileFor(ColorSpace::DisplayP3).size()).kind == Kind::DisplayP3);
  auto adobe = adobeRgb();
  EXPECT(parseIccProfile(adobe.data(), adobe.size()).kind == Kind::Matrix);
  // Same primaries as sRGB but a gamma 2.2 curve: close, yet not "equivalent": converted rather than ignored.
  const double sr[3] = {0.43607, 0.22249, 0.01392}, sg[3] = {0.38515, 0.71687, 0.09708}, sb[3] = {0.14307, 0.06061, 0.71410};
  auto g22 = makeMatrixProfile("g22", sr, sg, sb, 1.4);
  EXPECT(parseIccProfile(g22.data(), g22.size()).kind == Kind::Matrix);
  // Things we do not understand are reported as unsupported, never as garbage conversions.
  EXPECT(parseIccProfile(nullptr, 0).kind == Kind::Unsupported);
  std::vector<uint8_t> junk(500, 0x41);
  EXPECT(parseIccProfile(junk.data(), junk.size()).kind == Kind::Unsupported);
  auto gray = adobe; std::memcpy(&gray[16], "GRAY", 4);
  EXPECT(parseIccProfile(gray.data(), gray.size()).kind == Kind::Unsupported);
  auto lab = adobe; std::memcpy(&lab[20], "Lab ", 4);
  EXPECT(parseIccProfile(lab.data(), lab.size()).kind == Kind::Unsupported);
  auto noMatrix = adobe; std::memcpy(&noMatrix[132 + 24], "A2B0", 4);   // the rXYZ entry becomes a LUT tag: no colorant matrix
  EXPECT(parseIccProfile(noMatrix.data(), noMatrix.size()).kind == Kind::Unsupported);
}

TEST(icc_parse_survives_truncation_and_corruption) {
  auto adobe = adobeRgb();
  for (size_t n = 0; n < adobe.size(); n += 7) parseIccProfile(adobe.data(), n);
  for (size_t i = 0; i < adobe.size(); i += 3)
    for (int v : {0x00, 0xFF, 0x80}) {
      auto b = adobe;
      b[i] = uint8_t(v);
      auto p = parseIccProfile(b.data(), b.size());
      if (p.kind == IccInput::Kind::Matrix) {   // a converted profile must still produce finite, in-range output
        uint8_t px[8] = {10, 200, 90, 255, 250, 3, 130, 255};
        convertToSrgb(p, px, 2, 1, 8);
      }
    }
  // A huge tag count or offsets beyond the end are handled.
  auto big = adobe; big[128] = 0xFF; big[129] = 0xFF;
  EXPECT(parseIccProfile(big.data(), big.size()).kind == IccInput::Kind::Unsupported);
}

TEST(icc_matrix_conversion_is_colourimetrically_sensible) {
  auto adobe = adobeRgb();
  const IccInput p = parseIccProfile(adobe.data(), adobe.size());
  auto convert = [&](uint8_t r, uint8_t g, uint8_t b) {
    uint8_t px[4] = {r, g, b, 255};
    convertToSrgb(p, px, 1, 1, 4);
    return std::array<int, 4>{px[0], px[1], px[2], px[3]};
  };
  // Neutrals stay neutral (the Adobe and sRGB curves differ slightly, but R=G=B must survive).
  for (int v : {0, 30, 128, 220, 255}) { auto o = convert(v, v, v); EXPECT(std::abs(o[0] - o[1]) <= 1 && std::abs(o[1] - o[2]) <= 1); EXPECT(std::abs(o[0] - v) <= 8); }
  // The same numbers mean a more saturated colour in the wider Adobe gamut.
  auto o = convert(200, 100, 50);
  EXPECT(o[0] > 205 && o[2] < 50);
  EXPECT(std::abs(o[1] - 100) < 22);
  // Pure Adobe green is outside sRGB: it clips rather than wrapping.
  auto g = convert(0, 255, 0);
  EXPECT_EQ(g[1], 255); EXPECT_EQ(g[0], 0);
  EXPECT_EQ(g[3], 255);   // alpha untouched
}

TEST(embedded_profiles_are_honoured_when_decoding) {
  if (!isFormatSupported(ImageFormat::Jpeg)) return;
  auto jpeg = encodeImage(*flat(32, 32, 200, 100, 50), ImageFormat::Jpeg, 98).take();

  // Adobe RGB: pixels are converted, so the file no longer looks washed out when treated as sRGB.
  auto adobeFile = jpegWithIcc(jpeg, adobeRgb());
  auto fromAdobe = decodeImage(adobeFile.data(), adobeFile.size());
  EXPECT(fromAdobe.ok());
  auto plain = decodeImage(jpeg.data(), jpeg.size());
  EXPECT(plain.ok());
  if (!fromAdobe || !plain) return;
  EXPECT(fromAdobe.value()->colorSpace() == ColorSpace::SRGB);
  EXPECT(fromAdobe.value()->row<uint8_t>(16)[16 * 4] > plain.value()->row<uint8_t>(16)[16 * 4] + 4);   // redder

  // Display P3: tagged, and the pipeline converts exactly (a P3 colour exported as sRGB is clipped/shifted).
  const auto& p3 = iccProfileFor(ColorSpace::DisplayP3);
  auto p3File = jpegWithIcc(jpeg, p3, 1000);   // forces several APP2 segments
  auto fromP3 = decodeImage(p3File.data(), p3File.size());
  EXPECT(fromP3.ok());
  if (fromP3) EXPECT(fromP3.value()->colorSpace() == ColorSpace::DisplayP3);

  // sRGB profile: untouched. Damaged or missing sequence: ignored, not an error.
  const auto& srgb = iccProfileFor(ColorSpace::SRGB);
  auto sFile = jpegWithIcc(jpeg, srgb);
  auto fromS = decodeImage(sFile.data(), sFile.size());
  EXPECT(fromS.ok());
  if (fromS) EXPECT(fromS.value()->colorSpace() == ColorSpace::SRGB);
  auto broken = jpegWithIcc(jpeg, p3, 1000);
  for (size_t i = 0; i + 4 < broken.size() && i < 200; ++i)   // corrupt the first segment's sequence number
    if (broken[i] == 'I' && broken[i + 1] == 'C' && broken[i + 2] == 'C') { broken[i + 12] = 9; break; }
  EXPECT(decodeImage(broken.data(), broken.size()).ok());

  // End to end with our own writer: a Display P3 export decodes as Display P3 again.
  if (isFormatSupported(ImageFormat::Png)) {
    const std::string path = (fs::temp_directory_path() / ("lightspot_p3rt_" + std::to_string(::getpid()) + ".png")).string();
    auto img = flat(48, 32, 230, 40, 40);
    Renderer r;
    ExportOptions p3o; p3o.outputSpace = ColorSpace::DisplayP3;
    auto sink = createFileSink(path, ImageFormat::Png).take();
    EXPECT(r.exportTiled(ImagePtr(img), EditDocument{}, *sink, p3o).ok());
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    fs::remove(path);
    EXPECT(extractPngIcc(bytes.data(), bytes.size()) == p3);          // the zlib round trip returns our exact profile
    auto back = decodeImage(bytes.data(), bytes.size());
    EXPECT(back.ok());
    if (back) EXPECT(back.value()->colorSpace() == ColorSpace::DisplayP3);
  }
}
