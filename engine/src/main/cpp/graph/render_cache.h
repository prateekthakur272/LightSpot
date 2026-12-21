// Byte-bounded LRU cache of intermediate render results. Thread-safe.
#pragma once

#include <cstdint>
#include <list>
#include <mutex>
#include <unordered_map>

#include "image/image.h"

namespace lightspot {

class RenderCache {
 public:
  explicit RenderCache(size_t maxBytes) : maxBytes_(maxBytes) {}

  ImagePtr get(uint64_t key);
  void put(uint64_t key, ImagePtr image);
  void clear();

  size_t bytes() const;
  size_t entries() const;
  size_t maxBytes() const { return maxBytes_; }

 private:
  struct Entry { uint64_t key; ImagePtr image; size_t bytes; };
  void evictLocked();

  const size_t maxBytes_;
  mutable std::mutex mu_;
  std::list<Entry> lru_;  // front = most recently used
  std::unordered_map<uint64_t, std::list<Entry>::iterator> index_;
  size_t bytes_ = 0;
};

}  // namespace lightspot
