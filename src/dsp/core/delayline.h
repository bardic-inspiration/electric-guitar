// Circular delay buffer with integer, linear and cubic (Catmull-Rom) reads.
#pragma once
#include <vector>
#include "math.h"

namespace gx {

struct DelayLine {
  std::vector<float> b;
  int mask = 0, w = 0;

  // capacity in samples, rounded up to a power of two
  void resize(int capacity) {
    int n = 16;
    while (n < capacity + 8) n <<= 1;
    b.assign(size_t(n), 0.0f);
    mask = n - 1; w = 0;
  }
  void clear() { std::fill(b.begin(), b.end(), 0.0f); }
  int size() const { return mask + 1; }

  inline void write(float x) { b[size_t(w)] = x; w = (w + 1) & mask; }
  // value written `d` samples before the next write position (d >= 1 is the most recent sample)
  inline float at(int d) const { return b[size_t((w - d) & mask)]; }
  inline float linear(double d) const {
    const int i = int(d);
    const float t = float(d - i);
    const float x0 = at(i), x1 = at(i + 1);
    return x0 + (x1 - x0) * t;
  }
  inline float cubic(double d) const {
    double pos = double(w) - d;
    if (pos < 0) pos += double(mask + 1);
    const int i = int(pos);
    const float t = float(pos - i);
    const float xm = b[size_t((i - 1) & mask)], x0 = b[size_t(i & mask)], x1 = b[size_t((i + 1) & mask)], x2 = b[size_t((i + 2) & mask)];
    const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
  }
};

}  // namespace gx
