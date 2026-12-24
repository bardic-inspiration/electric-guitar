// A test harness small enough to read in one sitting. TEST(group, name) { ... CHECK(...) ... }
#pragma once
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace gxt {

struct Case { const char* name; void (*fn)(); };
std::vector<Case>& cases();
struct Reg { Reg(const char* n, void (*f)()) { cases().push_back({ n, f }); } };

struct State {
  int checks = 0, failed = 0;
  bool caseFailed = false;
  bool update = false;            // --update: rewrite golden files instead of comparing
  std::string source;             // repository root, for data files
};
State& state();
void fail(const char* file, int line, const std::string& msg);
std::string fmt(const char* f, ...);

}  // namespace gxt

#define TEST(group, name)                                                            \
  static void gxt_##group##_##name();                                                \
  static const gxt::Reg gxt_reg_##group##_##name(#group "." #name, gxt_##group##_##name); \
  static void gxt_##group##_##name()

#define CHECK(cond) \
  do { gxt::state().checks++; if (!(cond)) gxt::fail(__FILE__, __LINE__, #cond); } while (0)
#define CHECK_MSG(cond, ...) \
  do { gxt::state().checks++; if (!(cond)) gxt::fail(__FILE__, __LINE__, std::string(#cond) + "  " + gxt::fmt(__VA_ARGS__)); } while (0)
#define CHECK_NEAR(a, b, tol)                                                                     \
  do {                                                                                            \
    gxt::state().checks++;                                                                        \
    const double gxt_a = double(a), gxt_b = double(b);                                            \
    if (!(std::abs(gxt_a - gxt_b) <= double(tol)))                                                \
      gxt::fail(__FILE__, __LINE__, gxt::fmt("%s = %g, expected %g +/- %g  (%s)", #a, gxt_a, gxt_b, double(tol), #b)); \
  } while (0)
