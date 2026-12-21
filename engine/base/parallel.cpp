#include "base/parallel.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace lightspot {

namespace {
std::atomic<int> g_maxThreads{0};
}

void setMaxThreads(int n) { g_maxThreads.store(std::max(0, n)); }

void parallelRows(int rows, const std::function<void(int, int)>& fn, int minRowsPerTask) {
  if (rows <= 0) return;
  int limit = g_maxThreads.load();
  if (limit == 0) limit = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  const int tasks = std::max(1, std::min(limit, rows / std::max(1, minRowsPerTask)));
  if (tasks == 1) {
    fn(0, rows);
    return;
  }
  std::vector<std::thread> threads;
  threads.reserve(tasks - 1);
  const int chunk = (rows + tasks - 1) / tasks;
  for (int t = 1; t < tasks; ++t) {
    const int y0 = t * chunk;
    const int y1 = std::min(rows, y0 + chunk);
    if (y0 >= y1) break;
    threads.emplace_back([&fn, y0, y1] { fn(y0, y1); });
  }
  fn(0, std::min(rows, chunk));
  for (auto& th : threads) th.join();
}

}  // namespace lightspot
