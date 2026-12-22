#include "graph/render_cache.h"

namespace lightspot {

ImagePtr RenderCache::get(uint64_t key) {
  std::lock_guard<std::mutex> lock(mu_);
  auto it = index_.find(key);
  if (it == index_.end()) return nullptr;
  lru_.splice(lru_.begin(), lru_, it->second);
  return it->second->image;
}

void RenderCache::put(uint64_t key, ImagePtr image) {
  if (!image) return;
  std::lock_guard<std::mutex> lock(mu_);
  if (auto it = index_.find(key); it != index_.end()) {
    bytes_ -= it->second->bytes;
    lru_.erase(it->second);
    index_.erase(it);
  }
  const size_t sz = image->sizeBytes();
  lru_.push_front({key, std::move(image), sz});
  index_[key] = lru_.begin();
  bytes_ += sz;
  evictLocked();
}

// Evicts least-recently-used entries until under budget. The newest entry is
// always kept, even if it alone exceeds the budget, so a render can finish.
void RenderCache::evictLocked() {
  while (bytes_ > maxBytes_ && lru_.size() > 1) {
    const Entry& victim = lru_.back();
    bytes_ -= victim.bytes;
    index_.erase(victim.key);
    lru_.pop_back();
  }
}

void RenderCache::setMaxBytes(size_t bytes) {
  std::lock_guard<std::mutex> lock(mu_);
  maxBytes_ = bytes;
  evictLocked();
}

void RenderCache::trimTo(size_t bytes) {
  std::lock_guard<std::mutex> lock(mu_);
  while (bytes_ > bytes && !lru_.empty()) {
    const Entry& victim = lru_.back();
    bytes_ -= victim.bytes;
    index_.erase(victim.key);
    lru_.pop_back();
  }
}

void RenderCache::clear() {
  std::lock_guard<std::mutex> lock(mu_);
  lru_.clear();
  index_.clear();
  bytes_ = 0;
}

size_t RenderCache::bytes() const { std::lock_guard<std::mutex> lock(mu_); return bytes_; }
size_t RenderCache::entries() const { std::lock_guard<std::mutex> lock(mu_); return lru_.size(); }

}  // namespace lightspot
