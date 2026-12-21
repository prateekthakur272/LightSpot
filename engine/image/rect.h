#pragma once

#include <algorithm>

namespace lightspot {

// Integer pixel rectangle: [x, x+w) x [y, y+h).
struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
  bool empty() const { return w <= 0 || h <= 0; }
  long long area() const { return empty() ? 0 : static_cast<long long>(w) * h; }
  bool contains(const Rect& o) const { return o.x >= x && o.y >= y && o.right() <= right() && o.bottom() <= bottom(); }
  bool operator==(const Rect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }

  // Grows by `m` on every side, then clips to [0,W) x [0,H).
  Rect expanded(int m, int W, int H) const {
    const int x0 = std::max(0, x - m), y0 = std::max(0, y - m);
    const int x1 = std::min(W, right() + m), y1 = std::min(H, bottom() + m);
    return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
  }
  Rect translated(int dx, int dy) const { return {x + dx, y + dy, w, h}; }
};

}  // namespace lightspot
