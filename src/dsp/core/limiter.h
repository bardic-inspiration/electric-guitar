// Output safety: a stereo peak limiter with instant attack and a smooth release. No look-ahead,
// so it adds no delay; it is a seat belt for the speakers and ears, not a mastering tool.
// Same law as the web version's gx-limit worklet (ceiling 0.944, 80 ms release).
#pragma once
#include <cmath>
#include "math.h"

namespace gx {

struct Limiter {
  static constexpr float kCeiling = 0.944f;
  float g = 1, rel = 0;
  void prepare(double sr) { rel = float(1.0 - std::exp(-1.0 / (sr * 0.08))); g = 1; }
  void reset() { g = 1; }
  // in place; returns the lowest gain applied
  inline float process(float* l, float* r, int n) {
    float mn = 1;
    for (int i = 0; i < n; i++) {
      const float a = std::max(std::abs(l[i]), std::abs(r[i])), t = a > kCeiling ? kCeiling / a : 1.0f;
      g += (1.0f - g) * rel;
      if (t < g) g = t;
      if (g < mn) mn = g;
      l[i] *= g; r[i] *= g;
    }
    return mn;
  }
};

}  // namespace gx
