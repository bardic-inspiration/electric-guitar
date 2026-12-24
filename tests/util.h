// Shared helpers for the module and engine tests.
#pragma once
#include <cmath>
#include <string>
#include <vector>
#include "analysis.h"
#include "engine.h"
#include "offline.h"
#include "test.h"

namespace gxt {
using namespace gx;

inline std::vector<float> with(const Module& m, std::initializer_list<std::pair<const char*, float>> kv, const char* preset = "") {
  std::vector<float> p = presetValues(m, preset);
  for (const auto& [k, v] : kv) {
    const int i = m.info().paramIndex(k);
    if (i < 0) fail(__FILE__, __LINE__, std::string("no parameter ") + k);
    else p[size_t(i)] = v;
  }
  return p;
}
inline Audio mono(std::vector<float> x, double sr = 48000) { Audio a; a.sr = sr; a.l = std::move(x); return a; }
inline bool allFinite(const Audio& a) {
  for (float v : a.l) if (!std::isfinite(v)) return false;
  for (float v : a.r) if (!std::isfinite(v)) return false;
  return true;
}
inline float peak(const std::vector<float>& x, size_t from = 0, size_t to = size_t(-1)) {
  float p = 0;
  for (size_t i = from; i < std::min(to, x.size()); i++) p = std::max(p, std::abs(x[i]));
  return p;
}
inline double rms(const std::vector<float>& x, size_t from = 0, size_t to = size_t(-1)) {
  to = std::min(to, x.size());
  return to > from ? rmsDb(x.data() + from, int(to - from)) : -120.0;
}
// level of the band around hz, dB
inline double bandDb(const std::vector<float>& x, double hz, double sr = 48000, double widthOct = 0.5) {
  const int size = 8192;
  const std::vector<double> ps = powerSpectrum(x.data(), int(x.size()), size);
  double e = 1e-30;
  const double lo = hz * std::pow(2.0, -widthOct / 2), hi = hz * std::pow(2.0, widthOct / 2);
  for (int i = 1; i <= size / 2; i++) { const double f = i * sr / size; if (f >= lo && f < hi) e += ps[size_t(i)]; }
  return 10 * std::log10(e);
}
// gain of a module (or anything) at hz, measured with a sine: dB
template <class Run>
double gainAt(Run&& run, double hz, double sr = 48000, float amp = 0.05f) {
  const Audio y = run(mono(sine(hz, 0.6, sr, amp), sr));
  const size_t n = y.l.size();
  return rms(y.l, n / 2, n) - (20 * std::log10(double(amp)) - 3.01);
}
}  // namespace gxt
