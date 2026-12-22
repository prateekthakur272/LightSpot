// Byte-bounded LRU cache of intermediate render results. Thread-safe.
#pragma once

#include <atomic>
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
  // Changes the budget (evicting down to it at once). Safe while other threads render.
  void setMaxBytes(size_t bytes);
  // Evicts least-recently-used entries until at most `bytes` remain (0 empties the cache), leaving the budget as it is.
  void trimTo(size_t bytes);

 private:
  struct Entry { uint64_t key; ImagePtr image; size_t bytes; };
  void evictLocked();

  std::atomic<size_t> maxBytes_;
  mutable std::mutex mu_;
  std::list<Entry> lru_;  // front = most recently used
  std::unordered_map<uint64_t, std::list<Entry>::iterator> index_;
  size_t bytes_ = 0;
};

}  // namespace lightspot
