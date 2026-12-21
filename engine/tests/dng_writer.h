// Writes minimal uncompressed CFA DNG files so RAW decoding can be tested end to end
// without shipping camera samples.
#pragma once

#include <cstdint>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace dng {

struct Spec {
  int width = 0, height = 0;
  std::vector<uint16_t> mosaic;        // width*height samples, row-major
  uint8_t cfa[4] = {0, 1, 1, 2};       // 2x2 pattern in reading order; 0=R 1=G 2=B
  uint16_t blackLevel = 0;
  uint16_t whiteLevel = 65535;
  double colorMatrix[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};   // XYZ -> camera RGB (ColorMatrix1)
  double asShotNeutral[3] = {1, 1, 1};                    // camera RGB of the as-shot white, G = 1
  int orientation = 1;                                    // EXIF orientation
  std::string make = "LightSpot", model = "Test Sensor";
  uint16_t illuminant = 21;                               // D65
};

namespace detail {
struct Entry { uint16_t tag, type; uint32_t count; std::vector<uint8_t> data; };
inline void put16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(x & 255); v.push_back(x >> 8); }
inline void put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back((x >> (8 * i)) & 255); }
inline Entry shorts(uint16_t tag, std::vector<uint16_t> vals) { Entry e{tag, 3, (uint32_t)vals.size(), {}}; for (auto x : vals) put16(e.data, x); return e; }
inline Entry longs(uint16_t tag, std::vector<uint32_t> vals) { Entry e{tag, 4, (uint32_t)vals.size(), {}}; for (auto x : vals) put32(e.data, x); return e; }
inline Entry bytes(uint16_t tag, std::vector<uint8_t> vals) { Entry e{tag, 1, (uint32_t)vals.size(), {}}; e.data = std::move(vals); return e; }
inline Entry ascii(uint16_t tag, const std::string& s) { Entry e{tag, 2, (uint32_t)s.size() + 1, {}}; e.data.assign(s.begin(), s.end()); e.data.push_back(0); return e; }
inline Entry rationals(uint16_t tag, const std::vector<double>& vals, bool isSigned) {
  Entry e{tag, (uint16_t)(isSigned ? 10 : 5), (uint32_t)vals.size(), {}};
  for (double v : vals) { const int32_t den = 1000000; put32(e.data, (uint32_t)(int32_t)(v * den)); put32(e.data, den); }
  return e;
}
}  // namespace detail

inline std::vector<uint8_t> write(const Spec& s) {
  using namespace detail;
  std::vector<Entry> es;
  es.push_back(longs(254, {0}));
  es.push_back(longs(256, {(uint32_t)s.width}));
  es.push_back(longs(257, {(uint32_t)s.height}));
  es.push_back(shorts(258, {16}));
  es.push_back(shorts(259, {1}));
  es.push_back(shorts(262, {32803}));               // CFA
  es.push_back(ascii(271, s.make));
  es.push_back(ascii(272, s.model));
  es.push_back(longs(273, {0}));                    // StripOffsets, patched below
  es.push_back(shorts(274, {(uint16_t)s.orientation}));
  es.push_back(shorts(277, {1}));
  es.push_back(longs(278, {(uint32_t)s.height}));
  es.push_back(longs(279, {(uint32_t)s.width * s.height * 2}));
  es.push_back(shorts(284, {1}));
  es.push_back(shorts(33421, {2, 2}));
  es.push_back(bytes(33422, {s.cfa[0], s.cfa[1], s.cfa[2], s.cfa[3]}));
  es.push_back(bytes(50706, {1, 4, 0, 0}));
  es.push_back(bytes(50707, {1, 1, 0, 0}));
  es.push_back(ascii(50708, s.make + " " + s.model));
  es.push_back(shorts(50714, {s.blackLevel}));
  es.push_back(shorts(50717, {s.whiteLevel}));
  es.push_back(rationals(50721, std::vector<double>(s.colorMatrix, s.colorMatrix + 9), true));
  es.push_back(rationals(50728, std::vector<double>(s.asShotNeutral, s.asShotNeutral + 3), false));
  es.push_back(shorts(50778, {s.illuminant}));
  std::sort(es.begin(), es.end(), [](const Entry& a, const Entry& b) { return a.tag < b.tag; });

  const uint32_t ifdSize = 2 + 12 * (uint32_t)es.size() + 4;
  uint32_t dataPos = 8 + ifdSize;
  std::vector<uint32_t> offsets(es.size());
  for (size_t i = 0; i < es.size(); ++i)
    if (es[i].data.size() > 4) { offsets[i] = dataPos; dataPos += (uint32_t)((es[i].data.size() + 1) & ~1u); }
  const uint32_t imageOffset = dataPos;
  for (auto& e : es) if (e.tag == 273) { e.data.clear(); put32(e.data, imageOffset); }

  std::vector<uint8_t> out = {'I', 'I', 42, 0};
  put32(out, 8);
  put16(out, (uint16_t)es.size());
  for (size_t i = 0; i < es.size(); ++i) {
    put16(out, es[i].tag); put16(out, es[i].type); put32(out, es[i].count);
    if (es[i].data.size() > 4) put32(out, offsets[i]);
    else { auto d = es[i].data; d.resize(4, 0); out.insert(out.end(), d.begin(), d.end()); }
  }
  put32(out, 0);
  for (auto& e : es) if (e.data.size() > 4) { out.insert(out.end(), e.data.begin(), e.data.end()); if (e.data.size() & 1) out.push_back(0); }
  for (uint16_t v : s.mosaic) put16(out, v);
  return out;
}

}  // namespace dng
