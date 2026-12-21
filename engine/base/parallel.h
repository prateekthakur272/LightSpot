// Minimal row-parallel loop used by pixel operations.
#pragma once

#include <functional>

namespace lightspot {

// Runs fn(y0, y1) over disjoint row ranges covering [0, rows). fn must not throw.
void parallelRows(int rows, const std::function<void(int, int)>& fn, int minRowsPerTask = 32);

// 0 = use hardware concurrency. 1 forces single-threaded (useful for debugging).
void setMaxThreads(int n);

}  // namespace lightspot
