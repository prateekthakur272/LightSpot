// Small non-cryptographic hashing helpers used for render-cache keys.
#pragma once

#include <cstdint>
#include <string_view>

namespace lightspot {

inline uint64_t hashString(std::string_view s, uint64_t h = 14695981039346656037ull) {
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ull;
  }
  return h;
}

inline uint64_t hashCombine(uint64_t a, uint64_t b) {
  // splitmix64-style finalizer over the pair.
  uint64_t x = a ^ (b + 0x9e3779b97f4a7c15ull + (a << 6) + (a >> 2));
  x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27; x *= 0x94d049bb133111ebull;
  x ^= x >> 31;
  return x;
}

}  // namespace lightspot
