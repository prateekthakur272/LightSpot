// EXIF handling for JPEG files: pulling the metadata out of a source and preparing it for an export.
// Only the TIFF payload is kept (the bytes after the "Exif\0\0" marker of the APP1 segment).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lightspot {

// The TIFF payload of the first EXIF APP1 segment of a JPEG stream; empty if there is none.
std::vector<uint8_t> extractJpegExif(const uint8_t* data, size_t size);

// The embedded ICC profile of a JPEG (APP2 "ICC_PROFILE" segments, joined in order) or PNG (zlib-compressed
// "iCCP" chunk; needs a build with PNG support). Empty if there is none or it is damaged or implausibly large.
std::vector<uint8_t> extractJpegIcc(const uint8_t* data, size_t size);
std::vector<uint8_t> extractPngIcc(const uint8_t* data, size_t size);

// XMP packet (the XML text) of a JPEG (APP1 "http://ns.adobe.com/xap/1.0/") or PNG (iTXt "XML:com.adobe.xmp").
std::vector<uint8_t> extractJpegXmp(const uint8_t* data, size_t size);
std::vector<uint8_t> extractPngXmp(const uint8_t* data, size_t size);
// IPTC-NAA records of a JPEG (the 0x0404 resource of its Photoshop APP13 block; other Photoshop resources, such
// as thumbnails, are dropped).
std::vector<uint8_t> extractJpegIptc(const uint8_t* data, size_t size);
// An APP13 payload ("Photoshop 3.0" + one 8BIM IPTC resource) around IPTC records, for writing.
std::vector<uint8_t> wrapIptcForJpeg(const std::vector<uint8_t>& records);
// The XMP corrected for an edited picture of w x h pixels that is already upright: orientation = 1, pixel
// dimensions updated, and embedded preview thumbnails (which show the unedited picture) removed.
std::vector<uint8_t> xmpForExport(const std::vector<uint8_t>& xmp, int w, int h);

// The EXIF orientation (1..8) stored in a TIFF payload; 1 if absent or invalid.
int tiffOrientation(const std::vector<uint8_t>& tiff);

// The payload of the "eXIf" chunk of a PNG stream (the whole TIFF); empty if there is none.
std::vector<uint8_t> extractPngExif(const uint8_t* data, size_t size);

// What a camera records, for files that do not carry EXIF themselves (RAW sources).
struct ExifFields {
  std::string make, model, lens;
  float iso = 0, shutterSeconds = 0, aperture = 0, focalLengthMm = 0;
  long long timestamp = 0;  // seconds since the epoch (UTC), 0 = unknown
  int width = 0, height = 0;
};
// A minimal little-endian TIFF payload with those fields in IFD0 / the Exif sub-IFD.
std::vector<uint8_t> buildExif(const ExifFields& f);

// A copy of `tiff` that is correct for an image whose pixels already have the orientation applied and
// that is now w x h:
//   * Orientation is reset to 1, pixel dimensions (if present) are set to w x h;
//   * the embedded thumbnail is removed, including its bytes (it shows the unedited picture);
//   * with stripLocation the GPS block is erased, including its values.
// Untrusted input: every offset is checked; returns an empty vector if the data is not valid EXIF.
std::vector<uint8_t> exifForExport(const std::vector<uint8_t>& tiff, int w, int h, bool stripLocation);

}  // namespace lightspot
