// Static waveshaper with first-order antiderivative anti-aliasing (ADAA). A curve is tabulated
// once over [-H, H] together with its exact running integral; outside the table the curve is
// treated as flat. ADAA replaces f(x[n]) with (F(x[n]) - F(x[n-1])) / (x[n] - x[n-1]), which is
// the clipped signal averaged over the sample interval: most of the aliasing of a memoryless
// clipper goes away for the price of half a sample of delay.
#pragma once
#include <functional>
#include <vector>
#include "math.h"

namespace gx {

struct ShaperTable {
  std::vector<float> f;
  std::vector<double> F;
  double H = 8, step = 0, inv = 0;
  int N = 0;

  ShaperTable() = default;
  // normalise = true scales the curve so its largest magnitude over the table is 1
  ShaperTable(const std::function<double(double)>& curve, double span = 8.0, int size = 4096, bool normalise = true) {
    build(curve, span, size, normalise);
  }
  void build(const std::function<double(double)>& curve, double span, int size, bool normalise) {
    H = span; N = size; step = 2.0 * H / (N - 1); inv = 1.0 / step;
    double pk = 1.0;
    if (normalise) {
      pk = 0;
      for (int i = 0; i <= 64; i++) pk = std::max(pk, std::abs(curve(-H + 2.0 * H * i / 64.0)));
      if (pk <= 0) pk = 1;
    }
    f.resize(size_t(N)); F.resize(size_t(N));
    for (int i = 0; i < N; i++) f[size_t(i)] = float(curve(-H + i * step) / pk);
    F[0] = 0;
    for (int i = 1; i < N; i++) F[size_t(i)] = F[size_t(i - 1)] + step * (double(f[size_t(i - 1)]) + double(f[size_t(i)])) / 2.0;
  }

  inline double fv(double v) const {
    if (!(v < H)) return f[size_t(N - 1)];     // written so that NaN lands here instead of indexing the table
    if (v <= -H) return f[0];
    const double p = (v + H) * inv;
    const int i = int(p);
    const double t = p - i;
    return f[size_t(i)] + (double(f[size_t(i + 1)]) - f[size_t(i)]) * t;
  }
  inline double Fv(double v) const {
    if (!(v < H)) return F[size_t(N - 1)] + f[size_t(N - 1)] * (v - H);
    if (v <= -H) return f[0] * (v + H);
    const double p = (v + H) * inv;
    const int i = int(p);
    const double t = p - i;
    return F[size_t(i)] + step * t * (f[size_t(i)] + 0.5 * (double(f[size_t(i + 1)]) - f[size_t(i)]) * t);
  }
};

struct Adaa {
  double pv = 0;
  void reset() { pv = 0; }
  inline double tick(const ShaperTable& t, double v) {
    const double d = v - pv;
    const double y = std::abs(d) < 1e-5 ? t.fv(0.5 * (v + pv)) : (t.Fv(v) - t.Fv(pv)) / d;
    pv = v;
    return y;
  }
};

}  // namespace gx
