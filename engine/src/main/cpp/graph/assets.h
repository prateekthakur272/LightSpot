// Process-wide store of binary assets that edit operations refer to by id (LUT files, overlay images).
//
// Operation parameters are JSON, which is a poor place for megabytes of pixels, so an operation holds an
// asset id instead. Ids are derived from the content, which keeps cache keys honest: a different file is a
// different id, and the same file registered twice is the same asset.
#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "filters/lut.h"
#include "image/image.h"

namespace lightspot {

class AssetStore {
 public:
  static AssetStore& global();

  // Parses and registers a .cube LUT; returns its id ("lut-<hash>").
  Result<std::string> putLut(std::string_view cubeText);
  // Registers an image (any format; stored as linear RGBA32F); returns its id ("img-<hash>").
  Result<std::string> putImage(const Image& image);

  std::shared_ptr<const Lut3D> lut(const std::string& id) const;
  ImagePtr image(const std::string& id) const;

  bool remove(const std::string& id);  // false if unknown
  size_t count() const;
  void clear();

 private:
  mutable std::mutex mutex_;
  std::map<std::string, std::shared_ptr<const Lut3D>> luts_;
  std::map<std::string, ImagePtr> images_;
};

}  // namespace lightspot
