// Deterministic mutation fuzzing of everything that parses untrusted bytes: image files (PNG, JPEG with EXIF/XMP/IPTC/ICC),
// ICC profiles, .cube LUTs, edit documents and presets. A mutated input may be rejected or accepted; it must never crash, hang or
// read out of bounds. Meant to run under AddressSanitizer / UBSan (scripts/verify.sh --sanitize); a plain run is a smoke test.
#include <random>

#include "color/icc.h"
#include "filters/lut.h"
#include "graph/edit_document.h"
#include "graph/preset.h"
#include "image-io/exif.h"
#include "image-io/image_io.h"
#include "test_util.h"
#include "test_image_files.h"

using namespace lightspot;
using namespace testutil;

namespace {

using Bytes = std::vector<uint8_t>;

Bytes mutate(const Bytes& in, std::mt19937& rng, int kind) {
  Bytes b = in;
  if (b.empty()) return b;
  auto at = [&] { return std::uniform_int_distribution<size_t>(0, b.size() - 1)(rng); };
  switch (kind % 6) {
    case 0: b[at()] ^= uint8_t(1u << (rng() % 8)); break;                                   // one bit
    case 1: for (int i = 0; i < 8; ++i) b[at()] = uint8_t(rng()); break;                    // a few random bytes
    case 2: b.resize(at()); break;                                                          // truncation
    case 3: { const size_t p = at(), n = std::min<size_t>(b.size() - p, 1 + rng() % 64); std::fill(b.begin() + p, b.begin() + p + n, uint8_t(rng() % 2 ? 0xFF : 0x00)); break; }
    case 4: { const size_t p = at(); b.insert(b.begin() + p, uint8_t(rng())); break; }      // insertion
    default: { const size_t p = at(), n = std::min<size_t>(b.size() - p, 1 + rng() % 32); b.erase(b.begin() + p, b.begin() + p + n); break; }   // deletion
  }
  return b;
}

Bytes sampleImage(ImageFormat fmt) {
  auto img = Image::create(48, 32, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 32; ++y) for (int x = 0; x < 48; ++x) { uint8_t* p = img->row<uint8_t>(y) + x * 4; p[0] = uint8_t(x * 5); p[1] = uint8_t(y * 8); p[2] = uint8_t((x ^ y) * 6); p[3] = 255; }
  auto bytes = encodeImage(*img, fmt, 85);
  return bytes ? bytes.take() : Bytes{};
}

// Wraps a JPEG with the metadata segments the decoder walks: EXIF, XMP, IPTC and a chunked ICC profile.
Bytes jpegWithMetadata(const Bytes& jpeg) {
  Bytes out(jpeg.begin(), jpeg.begin() + 2);
  auto seg = [&](uint8_t marker, const Bytes& body) { out.push_back(0xFF); out.push_back(marker); out.push_back(uint8_t((body.size() + 2) >> 8)); out.push_back(uint8_t((body.size() + 2) & 255)); out.insert(out.end(), body.begin(), body.end()); };
  Bytes exif = {'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0, 0x12, 0x01, 3, 0, 1, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0};
  seg(0xE1, exif);
  std::string xmpHeader = "http://ns.adobe.com/xap/1.0/";
  Bytes xmp(xmpHeader.begin(), xmpHeader.end()); xmp.push_back(0);
  const std::string packet = "<x:xmpmeta><rdf:Description tiff:Orientation=\"6\" exif:PixelXDimension=\"48\"><xmp:Thumbnails>zzz</xmp:Thumbnails></rdf:Description></x:xmpmeta>";
  xmp.insert(xmp.end(), packet.begin(), packet.end());
  seg(0xE1, xmp);
  Bytes ps = {'P', 'h', 'o', 't', 'o', 's', 'h', 'o', 'p', ' ', '3', '.', '0', 0, '8', 'B', 'I', 'M', 4, 4, 0, 0, 0, 0, 0, 6, 0x1C, 2, 5, 0, 1, 'x'};
  seg(0xED, ps);
  const auto& icc = iccProfileFor(ColorSpace::DisplayP3);
  const size_t half = icc.size() / 2;
  for (int part = 0; part < 2; ++part) {
    Bytes body = {'I', 'C', 'C', '_', 'P', 'R', 'O', 'F', 'I', 'L', 'E', 0, uint8_t(part + 1), 2};
    body.insert(body.end(), icc.begin() + (part ? half : 0), part ? icc.end() : icc.begin() + half);
    seg(0xE2, body);
  }
  out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
  return out;
}

}  // namespace

TEST(mutated_image_files_never_crash_the_decoders_or_metadata_parsers) {
  std::vector<Bytes> seeds;
  for (ImageFormat f : {ImageFormat::Png, ImageFormat::Jpeg, ImageFormat::Ppm}) { Bytes b = sampleImage(f); if (!b.empty()) seeds.push_back(b); }
  if (!seeds.empty() && isFormatSupported(ImageFormat::Jpeg)) seeds.push_back(jpegWithMetadata(sampleImage(ImageFormat::Jpeg)));
  seeds.push_back(Bytes(kPng16Untagged, kPng16Untagged + sizeof kPng16Untagged));
  seeds.push_back(Bytes(kPng16Srgb, kPng16Srgb + sizeof kPng16Srgb));
  seeds.push_back(Bytes(kCmykJpegMid, kCmykJpegMid + sizeof kCmykJpegMid));
  std::mt19937 rng(12345);
  long long accepted = 0, rejected = 0;
  for (const Bytes& seed : seeds) {
    for (int i = 0; i < 700; ++i) {
      const Bytes m = mutate(seed, rng, i);
      auto img = decodeImage(m.data(), m.size());
      if (img) {
        ++accepted;
        auto px = toRgba8(*img.value());           // everything downstream of a decode must be safe too
        EXPECT(px.ok());
        if (img.value()->width() * img.value()->height() <= 100000) encodeImage(*img.value(), ImageFormat::Ppm);
      } else {
        ++rejected;
      }
      extractJpegExif(m.data(), m.size()); extractJpegXmp(m.data(), m.size()); extractJpegIptc(m.data(), m.size()); extractJpegIcc(m.data(), m.size());
      extractPngExif(m.data(), m.size()); extractPngXmp(m.data(), m.size()); extractPngIcc(m.data(), m.size());
      sniffFormat(m.data(), m.size());
    }
  }
  EXPECT(accepted > 100);   // many mutations are survivable...
  EXPECT(rejected > 100);   // ...and many are not: both paths were exercised
}

TEST(mutated_icc_profiles_luts_and_documents_never_crash_the_parsers) {
  std::mt19937 rng(777);
  const Bytes icc(iccProfileFor(ColorSpace::DisplayP3));
  for (int i = 0; i < 1500; ++i) {
    const Bytes m = mutate(icc, rng, i);
    const IccInput p = parseIccProfile(m.data(), m.size());
    if (p.kind == IccInput::Kind::Matrix) { uint8_t px[8] = {1, 100, 250, 255, 200, 3, 9, 255}; convertToSrgb(p, px, 2, 1, 8); }
    exifForExport(Bytes(m.begin(), m.end()), 10, 10, true);
  }
  const std::string cube = "TITLE \"t\"\nLUT_3D_SIZE 3\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n" + [] { std::string s; for (int i = 0; i < 27; ++i) s += "0.5 0.25 0.75\n"; return s; }();
  const std::string doc = R"({"schemaVersion":1,"operations":[{"id":"a","type":"exposure","version":1,"enabled":true,"parameters":{"ev":1.5}},
      {"id":"b","type":"local","parameters":{"mask":[{"type":"radial","cx":0.5,"cy":0.5,"rx":0.3,"ry":0.2}],"operations":[{"type":"clarity","parameters":{"amount":40}}]}},
      {"id":"c","type":"curve","parameters":{"master":[[0,0],[0.5,0.6],[1,1]]}},{"id":"d","type":"heal","parameters":{"spots":[{"x":0.5,"y":0.5,"radius":0.05}]}}]})";
  const std::string preset = R"({"name":"x","brand":"b","operations":[{"type":"tone","parameters":{"contrast":20}},{"type":"color-grading","parameters":{"shadowsHue":200,"shadowsSat":40}}]})";
  auto mutateText = [&](const std::string& s, int i) { Bytes b = mutate(Bytes(s.begin(), s.end()), rng, i); return std::string(b.begin(), b.end()); };
  for (int i = 0; i < 1500; ++i) {
    parseCubeLut(mutateText(cube, i));
    if (auto d = EditDocument::parse(mutateText(doc, i)); d) { d.value().serialize(); d.value().toJson(); }
    if (auto p = Preset::parse(mutateText(preset, i)); p) { auto applied = applyPreset(EditDocument{}, p.value(), 0.5f); (void)applied; }
    Json::parse(mutateText(doc, i + 3));
  }
  // Pure garbage, and deeply nested JSON, must be rejected without exhausting the stack.
  Bytes junk(4096);
  for (auto& v : junk) v = uint8_t(rng());
  EXPECT(!decodeImage(junk.data(), junk.size()).ok());
  parseCubeLut(std::string(junk.begin(), junk.end()));
  EXPECT(!Json::parse(std::string(200000, '[')).ok());
  EXPECT(!Json::parse(std::string(200000, '{')).ok());
  std::string nested;
  for (int i = 0; i < 100000; ++i) nested += "{\"a\":";
  EXPECT(!Json::parse(nested).ok());
}
