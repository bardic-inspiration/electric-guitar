// gx_tests [filter ...] [--list] [--update]
//   filter: run only the cases whose name contains it ("core.", "engine.limiter" ...)
//   --update: regenerate tests/golden/*
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstring>
#include "test.h"

namespace gxt {
std::vector<Case>& cases() { static std::vector<Case> c; return c; }
State& state() { static State s; return s; }
void fail(const char* file, int line, const std::string& msg) {
  State& s = state();
  s.caseFailed = true;
  if (++s.failed <= 60) std::printf("    %s:%d: %s\n", file, line, msg.c_str());
}
std::string fmt(const char* f, ...) {
  char b[512];
  va_list ap;
  va_start(ap, f);
  std::vsnprintf(b, sizeof b, f, ap);
  va_end(ap);
  return b;
}
}  // namespace gxt

int main(int argc, char** argv) {
  using namespace gxt;
  std::vector<std::string> filters;
  bool list = false;
  state().source = GX_SOURCE_DIR;
  for (int i = 1; i < argc; i++) {
    if (!std::strcmp(argv[i], "--list")) list = true;
    else if (!std::strcmp(argv[i], "--update")) state().update = true;
    else filters.push_back(argv[i]);
  }
  std::vector<Case> all = cases();
  std::sort(all.begin(), all.end(), [](const Case& a, const Case& b) { return std::strcmp(a.name, b.name) < 0; });
  int ran = 0, bad = 0;
  for (const Case& c : all) {
    bool want = filters.empty();
    for (const auto& f : filters) want = want || std::strstr(c.name, f.c_str()) != nullptr;
    if (!want) continue;
    if (list) { std::printf("%s\n", c.name); continue; }
    state().caseFailed = false;
    const auto t0 = std::chrono::steady_clock::now();
    c.fn();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%s %-40s %7.0f ms\n", state().caseFailed ? "FAIL" : "ok  ", c.name, ms);
    std::fflush(stdout);
    ran++;
    bad += state().caseFailed;
  }
  if (list) return 0;
  std::printf("\n%d cases, %d checks, %d failed\n", ran, state().checks, bad);
  return bad ? 1 : 0;
}
