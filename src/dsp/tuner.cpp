#include "tuner.h"
#include <algorithm>
#include <cmath>

namespace gx {

std::string Tuner::noteName(int note) {
  static const char* const names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
  return std::string(names[((note % 12) + 12) % 12]) + std::to_string(int(std::floor(note / 12.0)) - 1);
}

Pitch Tuner::detect(const float* buf, int len, double sr, float a4) {
  Pitch out;
  const int n = len >> 1;
  const double fs = sr / 2;
  if (n < 64) return out;
  x_.resize(size_t(n)); d_.resize(size_t(n));
  double e = 0;
  for (int i = 0; i < n; i++) { const float v = (buf[2 * i] + buf[2 * i + 1]) * 0.5f; x_[size_t(i)] = v; e += double(v) * v; }
  if (std::sqrt(e / n) < 0.004) return out;                       // too quiet to judge

  const int W = n >> 1;
  const int tMin = std::max(2, int(std::floor(fs / 1400))), tMax = std::min(W - 2, int(std::ceil(fs / 55)));
  if (tMax <= tMin) return out;
  d_[0] = 1;
  double run = 0;
  for (int t = 1; t <= tMax; t++) {
    double s = 0;
    for (int j = 0; j < W; j++) { const double v = double(x_[size_t(j)]) - double(x_[size_t(j + t)]); s += v * v; }
    run += s;
    d_[size_t(t)] = run > 0 ? float(s * t / run) : 1.0f;            // cumulative mean normalised difference
  }
  int tau = -1;
  for (int t = tMin; t <= tMax; t++) {
    if (d_[size_t(t)] < 0.12f) {
      while (t + 1 <= tMax && d_[size_t(t + 1)] < d_[size_t(t)]) t++;
      tau = t;
      break;
    }
  }
  if (tau < 0) {
    int best = tMin;
    for (int t = tMin; t <= tMax; t++)
      if (d_[size_t(t)] < d_[size_t(best)]) best = t;
    if (d_[size_t(best)] > 0.25f) return out;
    tau = best;
  }
  const double a = d_[size_t(tau - 1)], b = d_[size_t(tau)], c = tau + 1 <= tMax ? d_[size_t(tau + 1)] : b, den = a - 2 * b + c;
  const double t = tau + (den != 0 ? 0.5 * (a - c) / den : 0);
  const double f = fs / t;
  const double m = 69 + 12 * std::log2(f / double(a4));
  out.valid = true;
  out.hz = float(f);
  out.note = int(std::lround(m));
  out.cents = float((m - out.note) * 100);
  out.name = noteName(out.note);
  return out;
}

}  // namespace gx
