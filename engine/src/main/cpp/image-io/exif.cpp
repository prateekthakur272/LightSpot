#include "image-io/exif.h"

#include <cmath>
#include <cstring>
#include <ctime>
#include <map>

#ifdef LIGHTSPOT_HAVE_PNG
#include <zlib.h>
#endif

namespace lightspot {

std::vector<uint8_t> extractJpegExif(const uint8_t* d, size_t n) {
  if (!d || n < 4 || d[0] != 0xFF || d[1] != 0xD8) return {};
  size_t p = 2;
  while (p + 4 <= n && d[p] == 0xFF) {
    const uint8_t marker = d[p + 1];
    if (marker == 0xDA || marker == 0xD9) break;
    const size_t len = (static_cast<size_t>(d[p + 2]) << 8) | d[p + 3];
    if (len < 2 || p + 2 + len > n) break;
    if (marker == 0xE1 && len >= 16 && std::memcmp(d + p + 4, "Exif\0\0", 6) == 0)
      return std::vector<uint8_t>(d + p + 10, d + p + 2 + len);
    p += 2 + len;
  }
  return {};
}

namespace {

struct Tiff {
  std::vector<uint8_t>& b;
  bool le;

  bool has(size_t o, size_t n) const { return o <= b.size() && n <= b.size() - o; }
  uint32_t u16(size_t o) const { return le ? (b[o] | (b[o + 1] << 8)) : ((b[o] << 8) | b[o + 1]); }
  uint32_t u32(size_t o) const {
    return le ? (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24)
              : ((uint32_t)b[o] << 24) | ((uint32_t)b[o + 1] << 16) | ((uint32_t)b[o + 2] << 8) | b[o + 3];
  }
  void put16(size_t o, uint32_t v) {
    if (le) { b[o] = v & 255; b[o + 1] = (v >> 8) & 255; } else { b[o] = (v >> 8) & 255; b[o + 1] = v & 255; }
  }
  void put32(size_t o, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[o + (le ? i : 3 - i)] = (v >> (8 * i)) & 255;
  }
  void zero(size_t o, size_t n) { if (has(o, n)) std::memset(&b[o], 0, n); }

  static size_t typeSize(uint32_t t) {
    switch (t) {
      case 1: case 2: case 6: case 7: return 1;
      case 3: case 8: return 2;
      case 4: case 9: case 11: return 4;
      case 5: case 10: case 12: return 8;
      default: return 0;
    }
  }

  // Calls fn(entryOffset, tag) for each entry of a well-formed IFD; false if the IFD is malformed.
  template <class F>
  bool entries(size_t ifd, F&& fn) const {
    if (!has(ifd, 2)) return false;
    const size_t n = u16(ifd);
    if (!has(ifd + 2, n * 12 + 4)) return false;
    for (size_t i = 0; i < n; ++i) fn(ifd + 2 + i * 12, u16(ifd + 2 + i * 12));
    return true;
  }

  // Erases an IFD and every out-of-line value it points to (leaves a valid, empty IFD).
  void eraseIfd(size_t ifd) {
    if (!has(ifd, 2)) return;
    const size_t n = u16(ifd);
    if (!has(ifd + 2, n * 12 + 4)) return;
    for (size_t i = 0; i < n; ++i) {
      const size_t e = ifd + 2 + i * 12;
      const size_t size = typeSize(u16(e + 2)) * static_cast<size_t>(u32(e + 4));
      if (size > 4) zero(u32(e + 8), size);
    }
    zero(ifd, 2 + n * 12 + 4);
  }

  // Sets a SHORT or LONG entry's single value.
  void setNumber(size_t e, uint32_t v) {
    const uint32_t type = u16(e + 2);
    if (u32(e + 4) != 1) return;
    if (type == 3) put16(e + 8, v);
    else if (type == 4) put32(e + 8, v);
  }
};

}  // namespace

std::vector<uint8_t> extractJpegIcc(const uint8_t* d, size_t n) {
  if (!d || n < 4 || d[0] != 0xFF || d[1] != 0xD8) return {};
  std::map<int, std::vector<uint8_t>> parts;
  int expected = 0;
  size_t p = 2, total = 0;
  while (p + 4 <= n && d[p] == 0xFF) {
    const uint8_t marker = d[p + 1];
    if (marker == 0xDA || marker == 0xD9) break;
    const size_t len = (static_cast<size_t>(d[p + 2]) << 8) | d[p + 3];
    if (len < 2 || p + 2 + len > n) break;
    if (marker == 0xE2 && len >= 16 && std::memcmp(d + p + 4, "ICC_PROFILE\0", 12) == 0) {
      const int seq = d[p + 16], count = d[p + 17];
      if (seq == 0 || count == 0 || (expected != 0 && count != expected)) return {};
      expected = count;
      total += len - 16;
      if (total > (16u << 20)) return {};
      parts[seq].assign(d + p + 18, d + p + 2 + len);
    }
    p += 2 + len;
  }
  if (expected == 0 || static_cast<int>(parts.size()) != expected) return {};
  std::vector<uint8_t> out;
  for (int i = 1; i <= expected; ++i) {
    auto it = parts.find(i);
    if (it == parts.end()) return {};
    out.insert(out.end(), it->second.begin(), it->second.end());
  }
  return out;
}

std::vector<uint8_t> extractPngIcc(const uint8_t* d, size_t n) {
#ifdef LIGHTSPOT_HAVE_PNG
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (!d || n < 8 || std::memcmp(d, sig, 8) != 0) return {};
  size_t p = 8;
  while (p + 12 <= n) {
    const size_t len = (size_t(d[p]) << 24) | (size_t(d[p + 1]) << 16) | (size_t(d[p + 2]) << 8) | d[p + 3];
    if (len > n - p - 12) break;
    if (std::memcmp(d + p + 4, "IDAT", 4) == 0) break;
    if (std::memcmp(d + p + 4, "iCCP", 4) == 0) {
      const uint8_t* c = d + p + 8;
      size_t k = 0;
      while (k < len && k < 80 && c[k] != 0) ++k;              // profile name
      if (k + 2 > len || c[k] != 0 || c[k + 1] != 0) return {};  // NUL, then compression method 0 (zlib)
      uLongf outLen = 8u << 20;  // a profile is never this large; refuse zip bombs beyond it
      std::vector<uint8_t> out(outLen);
      if (uncompress(out.data(), &outLen, c + k + 2, static_cast<uLong>(len - k - 2)) != Z_OK) return {};
      out.resize(outLen);
      return out;
    }
    p += 12 + len;
  }
#else
  (void)d; (void)n;
#endif
  return {};
}

namespace {

// Calls fn(markerByte, payloadPtr, payloadLen) for every JPEG segment before the scan.
template <class F>
void forEachJpegSegment(const uint8_t* d, size_t n, F&& fn) {
  if (!d || n < 4 || d[0] != 0xFF || d[1] != 0xD8) return;
  size_t p = 2;
  while (p + 4 <= n && d[p] == 0xFF) {
    const uint8_t marker = d[p + 1];
    if (marker == 0xDA || marker == 0xD9) break;
    const size_t len = (static_cast<size_t>(d[p + 2]) << 8) | d[p + 3];
    if (len < 2 || p + 2 + len > n) break;
    fn(marker, d + p + 4, len - 2);
    p += 2 + len;
  }
}

constexpr char kXmpHeader[] = "http://ns.adobe.com/xap/1.0/";  // followed by a NUL
constexpr size_t kXmpHeaderLen = sizeof(kXmpHeader);              // includes the NUL

}  // namespace

std::vector<uint8_t> extractJpegXmp(const uint8_t* d, size_t n) {
  std::vector<uint8_t> out;
  forEachJpegSegment(d, n, [&](uint8_t marker, const uint8_t* p, size_t len) {
    if (out.empty() && marker == 0xE1 && len > kXmpHeaderLen && std::memcmp(p, kXmpHeader, kXmpHeaderLen) == 0)
      out.assign(p + kXmpHeaderLen, p + len);
  });
  return out;
}

std::vector<uint8_t> extractJpegIptc(const uint8_t* d, size_t n) {
  std::vector<uint8_t> out;
  forEachJpegSegment(d, n, [&](uint8_t marker, const uint8_t* p, size_t len) {
    static const char hdr[] = "Photoshop 3.0";
    if (!out.empty() || marker != 0xED || len < sizeof(hdr) || std::memcmp(p, hdr, sizeof(hdr)) != 0) return;
    size_t o = sizeof(hdr);
    while (o + 12 <= len && std::memcmp(p + o, "8BIM", 4) == 0) {   // 8BIM, id(2), pascal name (padded even), size(4), data (padded even)
      const uint32_t id = (uint32_t(p[o + 4]) << 8) | p[o + 5];
      size_t q = o + 6;
      const size_t nameLen = p[q];
      q += 1 + nameLen;
      if ((1 + nameLen) % 2) ++q;
      if (q + 4 > len) return;
      const size_t size = (size_t(p[q]) << 24) | (size_t(p[q + 1]) << 16) | (size_t(p[q + 2]) << 8) | p[q + 3];
      q += 4;
      if (size > len - q) return;
      if (id == 0x0404) { out.assign(p + q, p + q + size); return; }
      o = q + size + (size % 2);
    }
  });
  return out;
}

std::vector<uint8_t> wrapIptcForJpeg(const std::vector<uint8_t>& rec) {
  std::vector<uint8_t> out;
  const char hdr[] = "Photoshop 3.0";
  out.insert(out.end(), hdr, hdr + sizeof(hdr));   // with its NUL
  const uint8_t head[] = {'8', 'B', 'I', 'M', 0x04, 0x04, 0x00, 0x00};   // resource 0x0404, empty name (padded)
  out.insert(out.end(), head, head + sizeof head);
  const uint32_t size = static_cast<uint32_t>(rec.size());
  for (int i = 3; i >= 0; --i) out.push_back((size >> (8 * i)) & 255);
  out.insert(out.end(), rec.begin(), rec.end());
  if (rec.size() % 2) out.push_back(0);
  return out;
}

std::vector<uint8_t> extractPngXmp(const uint8_t* d, size_t n) {
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (!d || n < 8 || std::memcmp(d, sig, 8) != 0) return {};
  size_t p = 8;
  while (p + 12 <= n) {
    const size_t len = (size_t(d[p]) << 24) | (size_t(d[p + 1]) << 16) | (size_t(d[p + 2]) << 8) | d[p + 3];
    if (len > n - p - 12) break;
    if (std::memcmp(d + p + 4, "IDAT", 4) == 0) break;
    if (std::memcmp(d + p + 4, "iTXt", 4) == 0) {
      const uint8_t* c = d + p + 8;
      static const char key[] = "XML:com.adobe.xmp";
      if (len > sizeof(key) + 4 && std::memcmp(c, key, sizeof(key)) == 0) {   // keyword + NUL
        size_t k = sizeof(key);
        const uint8_t compressed = c[k], method = c[k + 1];
        k += 2;
        while (k < len && c[k] != 0) ++k;   // language tag
        ++k;
        while (k < len && c[k] != 0) ++k;   // translated keyword
        ++k;
        if (k > len) return {};
        if (!compressed) return std::vector<uint8_t>(c + k, c + len);
#ifdef LIGHTSPOT_HAVE_PNG
        if (method == 0) {
          uLongf outLen = 4u << 20;
          std::vector<uint8_t> out(outLen);
          if (uncompress(out.data(), &outLen, c + k, static_cast<uLong>(len - k)) == Z_OK) { out.resize(outLen); return out; }
        }
#else
        (void)method;
#endif
        return {};
      }
    }
    p += 12 + len;
  }
  return {};
}

std::vector<uint8_t> xmpForExport(const std::vector<uint8_t>& xmp, int w, int h) {
  std::string s(xmp.begin(), xmp.end());
  // Sets key to value in both XMP spellings: key="..." and <key>...</key>.
  auto setValue = [&](const std::string& key, const std::string& value) {
    for (size_t pos = 0; (pos = s.find(key + "=\"", pos)) != std::string::npos;) {
      const size_t a = pos + key.size() + 2, b = s.find('"', a);
      if (b == std::string::npos) break;
      s.replace(a, b - a, value);
      pos = a + value.size();
    }
    const std::string open = "<" + key + ">", close = "</" + key + ">";
    for (size_t pos = 0; (pos = s.find(open, pos)) != std::string::npos;) {
      const size_t a = pos + open.size(), b = s.find(close, a);
      if (b == std::string::npos) break;
      s.replace(a, b - a, value);
      pos = a + value.size();
    }
  };
  setValue("tiff:Orientation", "1");
  setValue("tiff:ImageWidth", std::to_string(w));
  setValue("tiff:ImageLength", std::to_string(h));
  setValue("exif:PixelXDimension", std::to_string(w));
  setValue("exif:PixelYDimension", std::to_string(h));
  // Preview thumbnails (xmp:Thumbnails) show the picture as it was before the edit.
  for (size_t a; (a = s.find("<xmp:Thumbnails")) != std::string::npos;) {
    const size_t b = s.find("</xmp:Thumbnails>", a);
    if (b == std::string::npos) { s.erase(a); break; }
    s.erase(a, b + 17 - a);
  }
  return std::vector<uint8_t>(s.begin(), s.end());
}

int tiffOrientation(const std::vector<uint8_t>& tiff) {
  std::vector<uint8_t> copy = tiff;
  if (copy.size() < 8) return 1;
  const bool le = copy[0] == 'I' && copy[1] == 'I';
  if (!le && !(copy[0] == 'M' && copy[1] == 'M')) return 1;
  Tiff t{copy, le};
  if (t.u16(2) != 42) return 1;
  int result = 1;
  t.entries(t.u32(4), [&](size_t e, uint32_t tag) {
    if (tag == 0x0112 && t.u16(e + 2) == 3 && t.u32(e + 4) == 1) {
      const uint32_t v = t.u16(e + 8);
      if (v >= 1 && v <= 8) result = static_cast<int>(v);
    }
  });
  return result;
}

std::vector<uint8_t> extractPngExif(const uint8_t* d, size_t n) {
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  if (!d || n < 8 || std::memcmp(d, sig, 8) != 0) return {};
  size_t p = 8;
  while (p + 12 <= n) {
    const size_t len = (size_t(d[p]) << 24) | (size_t(d[p + 1]) << 16) | (size_t(d[p + 2]) << 8) | d[p + 3];
    if (len > n - p - 12) break;
    if (std::memcmp(d + p + 4, "eXIf", 4) == 0) return std::vector<uint8_t>(d + p + 8, d + p + 8 + len);
    if (std::memcmp(d + p + 4, "IDAT", 4) == 0) break;  // eXIf must precede the image data we care about
    p += 12 + len;
  }
  return {};
}

namespace {

struct Builder {
  std::vector<uint8_t> b;
  void u16(size_t o, uint32_t v) { b.resize(std::max(b.size(), o + 2)); b[o] = v & 255; b[o + 1] = v >> 8; }
  void u32(size_t o, uint32_t v) { b.resize(std::max(b.size(), o + 4)); for (int i = 0; i < 4; ++i) b[o + i] = (v >> (8 * i)) & 255; }
  // Appends out-of-line data (word aligned); returns its offset.
  size_t append(const void* data, size_t n) {
    while (b.size() % 2) b.push_back(0);
    const size_t at = b.size();
    b.resize(at + n);
    std::memcpy(&b[at], data, n);
    return at;
  }
};

struct Entry { uint32_t tag, type, count; uint32_t value; bool pointer; };

}  // namespace

std::vector<uint8_t> buildExif(const ExifFields& f) {
  auto ascii = [](const std::string& s) { return s.substr(0, 120) + '\0'; };
  auto datetime = [&]() {
    char buf[24] = {};
    const time_t t = static_cast<time_t>(f.timestamp);
    struct tm tmv;
    gmtime_r(&t, &tmv);
    std::strftime(buf, sizeof buf, "%Y:%m:%d %H:%M:%S", &tmv);
    return std::string(buf) + '\0';
  };
  auto rational = [](double v) -> std::pair<uint32_t, uint32_t> {
    if (v <= 0) return {0, 1};
    if (v < 1) return {1, static_cast<uint32_t>(std::lround(1.0 / v))};
    return {static_cast<uint32_t>(std::lround(v * 100)), 100};
  };

  Builder B;
  B.b = {'I', 'I', 42, 0};
  B.u32(4, 8);
  // Two IFDs are written (IFD0, then the Exif sub-IFD); out-of-line values go after them.
  struct Item { uint32_t tag, type, count; std::vector<uint8_t> data; uint32_t inlineValue; bool isInline; };
  std::vector<Item> ifd0, exif;
  auto addAscii = [&](std::vector<Item>& v, uint32_t tag, const std::string& s) {
    const std::string z = ascii(s);
    if (z.size() <= 4) { uint32_t val = 0; std::memcpy(&val, z.data(), z.size()); v.push_back({tag, 2, uint32_t(z.size()), {}, val, true}); }
    else v.push_back({tag, 2, uint32_t(z.size()), std::vector<uint8_t>(z.begin(), z.end()), 0, false});
  };
  auto addShort = [&](std::vector<Item>& v, uint32_t tag, uint32_t value) { v.push_back({tag, 3, 1, {}, value, true}); };
  auto addLong = [&](std::vector<Item>& v, uint32_t tag, uint32_t value) { v.push_back({tag, 4, 1, {}, value, true}); };
  auto addRational = [&](std::vector<Item>& v, uint32_t tag, double value) {
    const auto [num, den] = rational(value);
    std::vector<uint8_t> d(8);
    for (int i = 0; i < 4; ++i) { d[i] = (num >> (8 * i)) & 255; d[4 + i] = (den >> (8 * i)) & 255; }
    v.push_back({tag, 5, 1, std::move(d), 0, false});
  };

  if (!f.make.empty()) addAscii(ifd0, 0x010F, f.make);
  if (!f.model.empty()) addAscii(ifd0, 0x0110, f.model);
  addShort(ifd0, 0x0112, 1);
  if (f.timestamp > 0) addAscii(ifd0, 0x0132, datetime());
  ifd0.push_back({0x8769, 4, 1, {}, 0, true});  // Exif IFD pointer, patched below
  if (f.shutterSeconds > 0) addRational(exif, 0x829A, f.shutterSeconds);
  if (f.aperture > 0) addRational(exif, 0x829D, f.aperture);
  if (f.iso > 0) addShort(exif, 0x8827, static_cast<uint32_t>(std::min(65535.0f, f.iso)));
  if (f.timestamp > 0) addAscii(exif, 0x9003, datetime());
  if (f.focalLengthMm > 0) addRational(exif, 0x920A, f.focalLengthMm);
  if (f.width > 0) addLong(exif, 0xA002, static_cast<uint32_t>(f.width));
  if (f.height > 0) addLong(exif, 0xA003, static_cast<uint32_t>(f.height));
  if (!f.lens.empty()) addAscii(exif, 0xA434, f.lens);

  const size_t ifd0At = 8, exifAt = ifd0At + 2 + 12 * ifd0.size() + 4;
  const size_t dataStart = exifAt + 2 + 12 * exif.size() + 4;
  B.b.resize(dataStart, 0);
  auto writeIfd = [&](size_t at, std::vector<Item>& items) {
    B.u16(at, static_cast<uint32_t>(items.size()));
    for (size_t i = 0; i < items.size(); ++i) {
      Item& it = items[i];
      const size_t e = at + 2 + 12 * i;
      B.u16(e, it.tag); B.u16(e + 2, it.type); B.u32(e + 4, it.count);
      if (it.isInline) {
        if (it.type == 3) B.u16(e + 8, it.inlineValue); else B.u32(e + 8, it.inlineValue);
      } else {
        B.u32(e + 8, static_cast<uint32_t>(B.append(it.data.data(), it.data.size())));
      }
    }
    B.u32(at + 2 + 12 * items.size(), 0);
  };
  ifd0.back().inlineValue = static_cast<uint32_t>(exifAt);
  writeIfd(ifd0At, ifd0);
  writeIfd(exifAt, exif);
  return B.b;
}

std::vector<uint8_t> exifForExport(const std::vector<uint8_t>& tiff, int w, int h, bool stripLocation) {
  if (tiff.size() < 8 || tiff.size() > 0x10000) return {};
  std::vector<uint8_t> out = tiff;
  const bool le = out[0] == 'I' && out[1] == 'I';
  if (!le && !(out[0] == 'M' && out[1] == 'M')) return {};
  Tiff t{out, le};
  if (t.u16(2) != 42) return {};
  const size_t ifd0 = t.u32(4);
  size_t exifIfd = 0, gpsIfd = 0;
  const bool ok = t.entries(ifd0, [&](size_t e, uint32_t tag) {
    switch (tag) {
      case 0x0112: t.setNumber(e, 1); break;                       // Orientation
      case 0x0100: t.setNumber(e, static_cast<uint32_t>(w)); break;  // ImageWidth
      case 0x0101: t.setNumber(e, static_cast<uint32_t>(h)); break;  // ImageLength
      case 0x8769: exifIfd = t.u32(e + 8); break;
      case 0x8825: gpsIfd = t.u32(e + 8); break;
      default: break;
    }
  });
  if (!ok) return {};

  if (exifIfd)
    t.entries(exifIfd, [&](size_t e, uint32_t tag) {
      if (tag == 0xA002) t.setNumber(e, static_cast<uint32_t>(w));  // PixelXDimension
      if (tag == 0xA003) t.setNumber(e, static_cast<uint32_t>(h));  // PixelYDimension
    });
  if (stripLocation && gpsIfd) t.eraseIfd(gpsIfd);

  // IFD1 holds the thumbnail: wipe the JPEG bytes and unlink the IFD.
  const size_t nextPtr = ifd0 + 2 + static_cast<size_t>(t.u16(ifd0)) * 12;
  const size_t ifd1 = t.u32(nextPtr);
  if (ifd1) {
    size_t thumbOff = 0, thumbLen = 0;
    t.entries(ifd1, [&](size_t e, uint32_t tag) {
      if (tag == 0x0201) thumbOff = t.u32(e + 8);
      if (tag == 0x0202) thumbLen = t.u32(e + 8);
    });
    if (thumbOff && thumbLen) t.zero(thumbOff, thumbLen);
    t.eraseIfd(ifd1);
    t.put32(nextPtr, 0);
  }
  return out;
}

}  // namespace lightspot
