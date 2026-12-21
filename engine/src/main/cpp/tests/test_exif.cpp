#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "graph/renderer.h"
#include "image-io/exif.h"
#include "image-io/image_io.h"
#include "image-io/row_sink.h"
#include "test_util.h"

using namespace lightspot;
using namespace testutil;
namespace fs = std::filesystem;

namespace {

void le16(std::vector<uint8_t>& b, size_t o, uint32_t v) { b.resize(std::max(b.size(), o + 2)); b[o] = v & 255; b[o + 1] = v >> 8; }
void le32(std::vector<uint8_t>& b, size_t o, uint32_t v) { b.resize(std::max(b.size(), o + 4)); for (int i = 0; i < 4; ++i) b[o + i] = (v >> (8 * i)) & 255; }

// Little-endian TIFF: IFD0 {Orientation=6, ExifIFD, GPS IFD}, ExifIFD {PixelX/Y}, GPS {latitude, 24 bytes out of line},
// IFD1 thumbnail {offset, length} with 16 marker bytes (0xAB).
struct TestExif { std::vector<uint8_t> tiff; size_t gpsData = 0, thumb = 0; };
TestExif makeExif(int w, int h) {
  TestExif t;
  auto& b = t.tiff;
  b = {'I', 'I', 42, 0};
  le32(b, 4, 8);
  // IFD0 @8: 3 entries -> 2 + 36 + 4 = 42 bytes -> ends at 50
  le16(b, 8, 3);
  auto entry = [&](size_t at, uint32_t tag, uint32_t type, uint32_t count, uint32_t value) { le16(b, at, tag); le16(b, at + 2, type); le32(b, at + 4, count); le32(b, at + 8, value); };
  entry(10, 0x0112, 3, 1, 6);
  entry(22, 0x8769, 4, 1, 60);
  entry(34, 0x8825, 4, 1, 90);
  le32(b, 46, 140);                      // next IFD (thumbnail) @140
  le16(b, 60, 2);                         // ExifIFD @60: 2 entries -> 2 + 24 + 4 = 30 -> ends at 90
  entry(62, 0xA002, 4, 1, w);
  entry(74, 0xA003, 4, 1, h);
  le32(b, 86, 0);
  le16(b, 90, 1);                         // GPS @90: 1 entry -> 18 bytes -> ends at 108
  t.gpsData = 110;
  entry(92, 0x0002, 5, 3, 110);           // latitude: 3 rationals = 24 bytes @110
  le32(b, 104, 0);
  b.resize(140, 0);
  for (size_t i = 0; i < 24; ++i) b[110 + i] = 0x5A;
  le16(b, 140, 2);                        // IFD1 @140: 2 entries -> 30 bytes -> ends at 170
  t.thumb = 180;
  entry(142, 0x0201, 4, 1, 180);
  entry(154, 0x0202, 4, 1, 16);
  le32(b, 166, 0);
  b.resize(196, 0);
  for (size_t i = 0; i < 16; ++i) b[180 + i] = 0xAB;
  return t;
}

bool anyByte(const std::vector<uint8_t>& v, size_t off, size_t n, uint8_t value) {
  for (size_t i = 0; i < n; ++i) if (v[off + i] == value) return true;
  return false;
}

std::vector<uint8_t> withExif(const std::vector<uint8_t>& jpeg, const std::vector<uint8_t>& tiff) {
  std::vector<uint8_t> out(jpeg.begin(), jpeg.begin() + 2);
  const size_t len = tiff.size() + 8;
  out.push_back(0xFF); out.push_back(0xE1); out.push_back(len >> 8); out.push_back(len & 255);
  for (char c : {'E', 'x', 'i', 'f', '\0', '\0'}) out.push_back(uint8_t(c));
  out.insert(out.end(), tiff.begin(), tiff.end());
  out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
  return out;
}

}  // namespace

TEST(exif_for_export_resets_orientation_size_thumbnail_and_optionally_gps) {
  TestExif t = makeExif(4000, 3000);
  auto kept = exifForExport(t.tiff, 640, 480, false);
  EXPECT_EQ(kept.size(), t.tiff.size());
  EXPECT_EQ(int(kept[10 + 8]), 1);                       // orientation 6 -> 1
  EXPECT_EQ(int(kept[62 + 8]) | (int(kept[62 + 9]) << 8), 640);   // PixelXDimension
  EXPECT_EQ(int(kept[74 + 8]) | (int(kept[74 + 9]) << 8), 480);
  EXPECT(!anyByte(kept, t.thumb, 16, 0xAB));             // thumbnail bytes are gone
  EXPECT_EQ(int(kept[46]), 0);                           // and unlinked
  EXPECT(anyByte(kept, t.gpsData, 24, 0x5A));            // GPS kept by default
  auto stripped = exifForExport(t.tiff, 640, 480, true);
  EXPECT(!anyByte(stripped, t.gpsData, 24, 0x5A));       // erased including the out-of-line values
  EXPECT_EQ(int(stripped[90]) | (int(stripped[91]) << 8), 0);  // GPS IFD is empty
  EXPECT_EQ(t.tiff[10 + 8], 6);                          // the input is untouched
}

TEST(exif_parsers_survive_hostile_input) {
  TestExif t = makeExif(10, 10);
  // Every truncation and every single-byte corruption must either work or return empty: never crash or hang.
  for (size_t n = 0; n < t.tiff.size(); ++n) exifForExport(std::vector<uint8_t>(t.tiff.begin(), t.tiff.begin() + n), 5, 5, true);
  for (size_t i = 0; i < t.tiff.size(); ++i)
    for (int v : {0x00, 0xFF, 0x7F, 0x80}) {
      auto b = t.tiff;
      b[i] = uint8_t(v);
      exifForExport(b, 5, 5, true);
    }
  EXPECT(exifForExport({}, 1, 1, false).empty());
  EXPECT(exifForExport(std::vector<uint8_t>(100, 0x41), 1, 1, false).empty());
  // Self-referencing offsets do not loop.
  auto loop = t.tiff;
  le32(loop, 4, 8); le32(loop, 46, 8);
  exifForExport(loop, 5, 5, true);
  const uint8_t junk[] = {0xFF, 0xD8, 0xFF, 0xE1, 0x00, 0x10, 'E', 'x', 'i', 'f', 0, 0, 'I', 'I'};
  EXPECT(extractJpegExif(junk, sizeof junk).size() <= 8);
  EXPECT(extractJpegExif(nullptr, 0).empty());
}

TEST(exif_flows_from_a_jpeg_source_into_the_exported_file) {
  if (!isFormatSupported(ImageFormat::Jpeg)) return;
  auto base = Image::create(160, 100, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 100; ++y) for (int x = 0; x < 160; ++x) { uint8_t* p = base->row<uint8_t>(y) + x * 4; p[0] = x; p[1] = y * 2; p[2] = 90; p[3] = 255; }
  auto jpeg = encodeImage(*base, ImageFormat::Jpeg, 92).take();
  TestExif t = makeExif(160, 100);
  auto file = withExif(jpeg, t.tiff);

  auto decoded = decodeImage(file.data(), file.size());
  EXPECT(decoded.ok());
  if (!decoded) return;
  EXPECT_EQ(decoded.value()->orientation(), 6);
  EXPECT(decoded.value()->exif() != nullptr);

  Renderer r;
  EditDocument doc;
  Operation crop; crop.id = "c"; crop.type = "crop"; crop.params = Json::parse(R"({"x":0,"y":0,"width":0.5,"height":1})").take();
  doc.operations.push_back(crop);
  const std::string path = (fs::temp_directory_path() / ("lightspot_exif_" + std::to_string(::getpid()) + ".jpg")).string();

  auto exportWith = [&](bool keep, bool strip) {
    ExportOptions eo; eo.keepMetadata = keep; eo.stripLocation = strip;
    auto sink = createFileSink(path, ImageFormat::Jpeg, 90).take();
    EXPECT(r.exportTiled(ImagePtr(decoded.value()), doc, *sink, eo).ok());
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  };

  auto out = exportWith(true, false);
  auto exif = extractJpegExif(out.data(), out.size());
  EXPECT(!exif.empty());
  if (!exif.empty()) {
    EXPECT_EQ(int(exif[10 + 8]), 1);                          // upright now (orientation applied by the renderer)
    EXPECT(anyByte(exif, t.gpsData, 24, 0x5A));
    EXPECT(!anyByte(exif, t.thumb, 16, 0xAB));
  }
  auto back = decodeImage(out.data(), out.size());
  EXPECT(back.ok());
  if (back) EXPECT_EQ(back.value()->orientation(), 1);        // a viewer will not rotate it again

  auto noLoc = exportWith(true, true);
  auto exif2 = extractJpegExif(noLoc.data(), noLoc.size());
  EXPECT(!exif2.empty());
  if (!exif2.empty()) EXPECT(!anyByte(exif2, t.gpsData, 24, 0x5A));

  if (isFormatSupported(ImageFormat::Png)) {   // PNG carries it as an eXIf chunk
    const std::string png = path + ".png";
    auto sink = createFileSink(png, ImageFormat::Png).take();
    EXPECT(r.exportTiled(ImagePtr(decoded.value()), doc, *sink, {}).ok());
    std::ifstream f(png, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    EXPECT(bytes.find("eXIf") != std::string::npos);
    fs::remove(png);
  }

  auto none = exportWith(false, false);
  EXPECT(extractJpegExif(none.data(), none.size()).empty());
  fs::remove(path);
}

TEST(exif_builder_round_trips_through_the_export_path) {
  ExifFields f;
  f.make = "ACME"; f.model = "Model Z"; f.lens = "35mm f/1.8 Prime"; f.iso = 400; f.shutterSeconds = 1.0f / 250; f.aperture = 1.8f;
  f.focalLengthMm = 35; f.timestamp = 1700000000; f.width = 6000; f.height = 4000;
  auto tiff = buildExif(f);
  EXPECT(tiff.size() > 60);
  EXPECT_EQ(tiffOrientation(tiff), 1);
  // It is valid to our own hardened parser, and the export patch fixes the size.
  auto out = exifForExport(tiff, 300, 200, true);
  EXPECT_EQ(out.size(), tiff.size());
  const std::string haystack(tiff.begin(), tiff.end());
  EXPECT(haystack.find("ACME") != std::string::npos);
  EXPECT(haystack.find("35mm f/1.8 Prime") != std::string::npos);
  EXPECT(haystack.find("2023:11:14 22:13:20") != std::string::npos);   // 1700000000 s, UTC
  // Empty fields still give a valid block.
  EXPECT(!exifForExport(buildExif(ExifFields{}), 1, 1, false).empty());
  // Orientation is read back from a block that carries one.
  EXPECT_EQ(tiffOrientation(makeExif(10, 10).tiff), 6);
  EXPECT_EQ(tiffOrientation({}), 1);
}

TEST(exif_from_png_sources_and_raw_sources) {
  if (!isFormatSupported(ImageFormat::Png)) return;
  // A PNG carrying an eXIf chunk (orientation 6): written by our own sink, read back by the decoder.
  auto src = Image::create(32, 24, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 24; ++y) for (int x = 0; x < 32; ++x) { uint8_t* p = src->row<uint8_t>(y) + x * 4; p[0] = x * 8; p[1] = y * 10; p[2] = 7; p[3] = 255; }
  src->setExif(std::make_shared<const std::vector<uint8_t>>(makeExif(32, 24).tiff));
  src->setOrientation(6);
  const std::string path = (fs::temp_directory_path() / ("lightspot_pngexif_" + std::to_string(::getpid()) + ".png")).string();
  Renderer r;
  auto sink = createFileSink(path, ImageFormat::Png).take();
  ExportOptions eo; eo.keepMetadata = true;
  EXPECT(r.exportTiled(ImagePtr(src), EditDocument{}, *sink, eo).ok());
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  fs::remove(path);
  auto back = decodeImage(bytes.data(), bytes.size());
  EXPECT(back.ok());
  if (!back) return;
  EXPECT(back.value()->exif() != nullptr);
  // The export reset orientation to 1 and rotated the pixels, so the file is upright: 24 x 32.
  EXPECT_EQ(back.value()->orientation(), 1);
  EXPECT_EQ(back.value()->width(), 24);
  EXPECT_EQ(extractPngExif(bytes.data(), bytes.size()).empty(), false);
  EXPECT(extractPngExif(bytes.data(), 7).empty());
}

// ---- XMP / IPTC

static const char* kXmp = R"(<?xpacket begin="" id="W5M0MpCehiHzreSzNTczkc9d"?><x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#">
<rdf:Description xmlns:tiff="http://ns.adobe.com/tiff/1.0/" xmlns:exif="http://ns.adobe.com/exif/1.0/" xmlns:dc="http://purl.org/dc/elements/1.1/" xmlns:xmp="http://ns.adobe.com/xap/1.0/"
 tiff:Orientation="6" tiff:ImageWidth="4000" exif:PixelXDimension="4000"><exif:PixelYDimension>3000</exif:PixelYDimension><tiff:ImageLength>3000</tiff:ImageLength>
<dc:title>Sunset at the pier</dc:title><xmp:Thumbnails><rdf:Alt><rdf:li>OLDPREVIEWBASE64</rdf:li></rdf:Alt></xmp:Thumbnails><xmp:Rating>4</xmp:Rating></rdf:Description></rdf:RDF></x:xmpmeta><?xpacket end="w"?>)";

static std::vector<uint8_t> bytesOf(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

static std::vector<uint8_t> app1Xmp(const std::string& xmp) {
  std::string seg = "http://ns.adobe.com/xap/1.0/";
  seg.push_back('\0');
  seg += xmp;
  std::vector<uint8_t> out = {0xFF, 0xE1, uint8_t((seg.size() + 2) >> 8), uint8_t((seg.size() + 2) & 255)};
  out.insert(out.end(), seg.begin(), seg.end());
  return out;
}

static std::vector<uint8_t> app13(const std::vector<uint8_t>& records, bool withThumbnailResource) {
  std::vector<uint8_t> body = wrapIptcForJpeg(records);   // Photoshop 3.0 + 0x0404
  if (withThumbnailResource) {                             // an extra resource that must not be carried over
    const uint8_t extra[] = {'8', 'B', 'I', 'M', 0x04, 0x09, 0, 0, 0, 0, 0, 4, 'T', 'H', 'U', 'M'};
    body.insert(body.end(), extra, extra + sizeof extra);
  }
  std::vector<uint8_t> out = {0xFF, 0xED, uint8_t((body.size() + 2) >> 8), uint8_t((body.size() + 2) & 255)};
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

static std::vector<uint8_t> insertSegments(const std::vector<uint8_t>& jpeg, const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
  std::vector<uint8_t> out(jpeg.begin(), jpeg.begin() + 2);
  out.insert(out.end(), a.begin(), a.end());
  out.insert(out.end(), b.begin(), b.end());
  out.insert(out.end(), jpeg.begin() + 2, jpeg.end());
  return out;
}

TEST(xmp_for_export_fixes_orientation_size_and_drops_previews) {
  auto fixed = xmpForExport(bytesOf(kXmp), 640, 480);
  const std::string s(fixed.begin(), fixed.end());
  EXPECT(s.find("tiff:Orientation=\"1\"") != std::string::npos);
  EXPECT(s.find("tiff:ImageWidth=\"640\"") != std::string::npos);
  EXPECT(s.find("exif:PixelXDimension=\"640\"") != std::string::npos);
  EXPECT(s.find("<exif:PixelYDimension>480</exif:PixelYDimension>") != std::string::npos);
  EXPECT(s.find("<tiff:ImageLength>480</tiff:ImageLength>") != std::string::npos);
  EXPECT(s.find("OLDPREVIEW") == std::string::npos);                  // thumbnail gone
  EXPECT(s.find("Sunset at the pier") != std::string::npos);          // the rest is untouched
  EXPECT(s.find("<xmp:Rating>4</xmp:Rating>") != std::string::npos);
  EXPECT(xmpForExport({}, 1, 1).empty());
  xmpForExport(bytesOf("tiff:Orientation=\"6"), 1, 1);                // unterminated: no crash
  xmpForExport(bytesOf("<xmp:Thumbnails><never closed"), 1, 1);
}

TEST(xmp_and_iptc_extractors_survive_hostile_input) {
  const std::vector<uint8_t> records = {0x1C, 0x02, 0x05, 0x00, 0x03, 'a', 'b', 'c'};
  auto jpeg = encodeImage(*Image::create(8, 8, PixelFormat::RGBA8, ColorSpace::SRGB).take(), ImageFormat::Ppm).take();  // any bytes
  std::vector<uint8_t> file = {0xFF, 0xD8};
  for (auto s : {app1Xmp(kXmp), app13(records, true)}) file.insert(file.end(), s.begin(), s.end());
  file.push_back(0xFF); file.push_back(0xD9);
  EXPECT(extractJpegXmp(file.data(), file.size()) == bytesOf(kXmp));
  EXPECT(extractJpegIptc(file.data(), file.size()) == records);       // only the IPTC resource, not the thumbnail one
  for (size_t n = 0; n < file.size(); ++n) { extractJpegXmp(file.data(), n); extractJpegIptc(file.data(), n); }
  for (size_t i = 0; i < file.size(); ++i) for (int v : {0, 0xFF, 0x7F}) { auto b = file; b[i] = uint8_t(v); extractJpegXmp(b.data(), b.size()); extractJpegIptc(b.data(), b.size()); }
  EXPECT(extractJpegXmp(nullptr, 0).empty() && extractJpegIptc(nullptr, 0).empty() && extractPngXmp(nullptr, 0).empty());
  (void)jpeg;
}

TEST(xmp_and_iptc_travel_to_exports_and_respect_strip_location) {
  if (!isFormatSupported(ImageFormat::Jpeg)) return;
  auto base = Image::create(120, 80, PixelFormat::RGBA8, ColorSpace::SRGB).take();
  for (int y = 0; y < 80; ++y) for (int x = 0; x < 120; ++x) { uint8_t* p = base->row<uint8_t>(y) + x * 4; p[0] = x * 2; p[1] = y * 3; p[2] = 60; p[3] = 255; }
  const std::vector<uint8_t> records = {0x1C, 0x02, 0x5A, 0x00, 0x05, 'P', 'a', 'r', 'i', 's'};   // IPTC City
  auto file = insertSegments(encodeImage(*base, ImageFormat::Jpeg, 92).take(), app1Xmp(kXmp), app13(records, true));
  auto src = decodeImage(file.data(), file.size());
  EXPECT(src.ok());
  if (!src) return;
  EXPECT(src.value()->xmp() != nullptr && src.value()->iptc() != nullptr);

  Renderer r;
  EditDocument doc;
  Operation crop; crop.id = "c"; crop.type = "crop"; crop.params = Json::parse(R"({"x":0,"y":0,"width":0.5,"height":1})").take();
  doc.operations.push_back(crop);
  const std::string path = (fs::temp_directory_path() / ("lightspot_xmp_" + std::to_string(::getpid()) + ".jpg")).string();
  auto run = [&](bool keep, bool strip) {
    ExportOptions eo; eo.keepMetadata = keep; eo.stripLocation = strip;
    auto sink = createFileSink(path, ImageFormat::Jpeg, 90).take();
    EXPECT(r.exportTiled(ImagePtr(src.value()), doc, *sink, eo).ok());
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  };

  auto out = run(true, false);
  auto xmp = extractJpegXmp(out.data(), out.size());
  const std::string xs(xmp.begin(), xmp.end());
  EXPECT(!xmp.empty());
  EXPECT(xs.find("tiff:Orientation=\"1\"") != std::string::npos);
  EXPECT(xs.find("exif:PixelXDimension=\"60\"") != std::string::npos);    // cropped to half the width
  EXPECT(xs.find("Sunset at the pier") != std::string::npos);
  EXPECT(xs.find("OLDPREVIEW") == std::string::npos);
  EXPECT(extractJpegIptc(out.data(), out.size()) == records);
  EXPECT(decodeImage(out.data(), out.size()).ok());                       // still a valid JPEG

  auto noLoc = run(true, true);
  EXPECT(extractJpegXmp(noLoc.data(), noLoc.size()).empty());
  EXPECT(extractJpegIptc(noLoc.data(), noLoc.size()).empty());
  auto none = run(false, false);
  EXPECT(extractJpegXmp(none.data(), none.size()).empty());
  EXPECT(extractJpegIptc(none.data(), none.size()).empty());

  if (isFormatSupported(ImageFormat::Png)) {   // XMP also goes into a PNG as an iTXt chunk
    const std::string png = path + ".png";
    auto sink = createFileSink(png, ImageFormat::Png).take();
    EXPECT(r.exportTiled(ImagePtr(src.value()), doc, *sink, {}).ok());
    std::ifstream f(png, std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    fs::remove(png);
    auto pxmp = extractPngXmp(bytes.data(), bytes.size());
    EXPECT(!pxmp.empty());
    EXPECT(std::string(pxmp.begin(), pxmp.end()).find("Sunset at the pier") != std::string::npos);
    auto back = decodeImage(bytes.data(), bytes.size());
    EXPECT(back.ok() && back.value()->xmp() != nullptr);
  }
  fs::remove(path);
}
