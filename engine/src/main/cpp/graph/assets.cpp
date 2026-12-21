#include "graph/assets.h"

#include <cstdio>

#include "base/hash.h"
#include "color/color.h"

namespace lightspot {

namespace {
std::string idOf(const char* prefix, uint64_t h1, uint64_t h2) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "%s-%016llx%016llx", prefix, static_cast<unsigned long long>(h1), static_cast<unsigned long long>(h2));
  return buf;
}
}  // namespace

AssetStore& AssetStore::global() {
  static AssetStore store;
  return store;
}

Result<std::string> AssetStore::putLut(std::string_view text) {
  auto lut = parseCubeLut(text);
  if (!lut) return lut.error();
  const std::string id = idOf("lut", hashString(text), hashString(text, 0x9E3779B97F4A7C15ull));
  std::lock_guard<std::mutex> lock(mutex_);
  luts_[id] = lut.take();
  return id;
}

Result<std::string> AssetStore::putImage(const Image& image) {
  auto working = toWorking(image);
  if (!working) return working.error();
  const std::string_view bytes(reinterpret_cast<const char*>(working.value()->data()), working.value()->sizeBytes());
  const uint64_t dims = (static_cast<uint64_t>(image.width()) << 32) | static_cast<uint32_t>(image.height());
  const std::string id = idOf("img", hashCombine(hashString(bytes), dims), hashString(bytes, 0x9E3779B97F4A7C15ull));
  std::lock_guard<std::mutex> lock(mutex_);
  images_[id] = ImagePtr(working.take());
  return id;
}

std::shared_ptr<const Lut3D> AssetStore::lut(const std::string& id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = luts_.find(id);
  return it == luts_.end() ? nullptr : it->second;
}

ImagePtr AssetStore::image(const std::string& id) const {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = images_.find(id);
  return it == images_.end() ? nullptr : it->second;
}

bool AssetStore::remove(const std::string& id) {
  std::lock_guard<std::mutex> lock(mutex_);
  return luts_.erase(id) + images_.erase(id) > 0;
}

size_t AssetStore::count() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return luts_.size() + images_.size();
}

void AssetStore::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  luts_.clear();
  images_.clear();
}

}  // namespace lightspot
