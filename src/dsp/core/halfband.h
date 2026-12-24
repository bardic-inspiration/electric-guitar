// Polyphase IIR half-band filters for 2x oversampling (elliptic design after Laurent de Soras'
// HIIR). They add about one sample of delay instead of the dozens a linear-phase FIR needs,
// which is the point: nothing in the dry path of this processor buffers audio.
#pragma once
#include <array>
#include <cmath>
#include "math.h"

namespace gx {

inline constexpr int kHalfbandMax = 8;

// nc all-pass coefficients for a transition band of tbw (fraction of the sample rate, < 0.5).
inline std::array<double, kHalfbandMax> halfbandCoefs(int nc, double tbw) {
  std::array<double, kHalfbandMax> c{};
  double k = std::tan((1.0 - tbw * 2.0) * kPi / 4.0);
  k *= k;
  const double kk = std::pow(1.0 - k * k, 0.25), e = 0.5 * (1.0 - kk) / (1.0 + kk), e4 = e * e * e * e;
  const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
  const int order = nc * 2 + 1;
  for (int n = 1; n <= nc; n++) {
    double num = 0, den = 0, t;
    int i = 0, j = 1;
    do {
      t = std::pow(q, double(i) * (i + 1)) * std::sin((i * 2 + 1) * n * kPi / order) * j;
      num += t; j = -j; i++;
    } while (std::abs(t) > 1e-100);
    i = 1; j = -1;
    do {
      t = std::pow(q, double(i) * i) * std::cos(i * 2 * n * kPi / order) * j;
      den += t; j = -j; i++;
    } while (std::abs(t) > 1e-100);
    const double w = num * std::pow(q, 0.25) / (den + 0.5), w2 = w * w;
    const double x = std::sqrt((1.0 - w2 * k) * (1.0 - w2 / k)) / (1.0 + w2);
    c[size_t(n - 1)] = (1.0 - x) / (1.0 + x);
  }
  return c;
}

// One two-path all-pass cascade. up(): one sample in, two out (s0 then s1).
// down(): two samples in (earlier, later), one out.
struct Halfband {
  std::array<double, kHalfbandMax> c{};
  std::array<double, kHalfbandMax + 2> m{};
  int n = 0;
  double s0 = 0, s1 = 0;

  void design(int nc, double tbw) { n = nc; c = halfbandCoefs(nc, tbw); reset(); }   // nc must be even
  void reset() { m.fill(0); s0 = s1 = 0; }

  inline void step(double a, double b) {
    for (int i = 2; i < n + 2; i += 2) {
      const double t0 = (a - m[size_t(i)]) * c[size_t(i - 2)] + m[size_t(i - 2)];
      const double t1 = (b - m[size_t(i + 1)]) * c[size_t(i - 1)] + m[size_t(i - 1)];
      m[size_t(i - 2)] = a; m[size_t(i - 1)] = b;
      a = t0; b = t1;
    }
    m[size_t(n)] = a; m[size_t(n + 1)] = b;
    s0 = a; s1 = b;
  }
  inline void up(double x) { step(x, x); }
  inline double down(double earlier, double later) { step(later, earlier); return 0.5 * (s0 + s1); }
};

}  // namespace gx
