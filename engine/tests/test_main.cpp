#include <cstring>

#include "test_util.h"

std::vector<TestCase>& testRegistry() { static std::vector<TestCase> r; return r; }
int g_failures = 0;

int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int ran = 0, failedTests = 0;
  for (auto& t : testRegistry()) {
    if (filter && !std::strstr(t.name, filter)) continue;
    const int before = g_failures;
    t.fn();
    ++ran;
    const bool ok = g_failures == before;
    if (!ok) ++failedTests;
    std::printf("[%s] %s\n", ok ? " ok " : "FAIL", t.name);
  }
  std::printf("\n%d tests, %d failed (%d failed checks)\n", ran, failedTests, g_failures);
  return g_failures == 0 ? 0 : 1;
}
