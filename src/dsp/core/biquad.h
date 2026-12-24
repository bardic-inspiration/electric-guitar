// Biquad filter with the Web Audio BiquadFilterNode coefficient formulas, so the web version's
// filter settings carry over unchanged. As there: low/highpass Q is in dB, shelves have a fixed
// slope and ignore Q, peaking and bandpass use a plain Q.
#pragma once
#include <complex>
#include "math.h"

namespace gx {

enum class Bq : uint8_t { Lowpass, Highpass, Bandpass, Peaking, Lowshelf, Highshelf, Notch, Allpass };

struct BiquadCoefs {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

  static BiquadCoefs make(Bq type, double f, double q, double gainDb, double fs) {
    const double w0 = kTau * clamp(f, 1.0, fs * 0.499) / fs;
    const double cs = std::cos(w0), sn = std::sin(w0);
    const double A = std::pow(10.0, gainDb / 40.0);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (type) {
      case Bq::Lowpass: {
        const double al = sn / (2.0 * std::pow(10.0, q / 20.0));
        b0 = (1 - cs) / 2; b1 = 1 - cs; b2 = (1 - cs) / 2; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al;
        break;
      }
      case Bq::Highpass: {
        const double al = sn / (2.0 * std::pow(10.0, q / 20.0));
        b0 = (1 + cs) / 2; b1 = -(1 + cs); b2 = (1 + cs) / 2; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al;
        break;
      }
      case Bq::Bandpass: {
        const double al = sn / (2.0 * std::max(q, 1e-4));
        b0 = al; b1 = 0; b2 = -al; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al;
        break;
      }
      case Bq::Notch: {
        const double al = sn / (2.0 * std::max(q, 1e-4));
        b0 = 1; b1 = -2 * cs; b2 = 1; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al;
        break;
      }
      case Bq::Allpass: {
        const double al = sn / (2.0 * std::max(q, 1e-4));
        b0 = 1 - al; b1 = -2 * cs; b2 = 1 + al; a0 = 1 + al; a1 = -2 * cs; a2 = 1 - al;
        break;
      }
      case Bq::Peaking: {
        const double al = sn / (2.0 * std::max(q, 1e-4));
        b0 = 1 + al * A; b1 = -2 * cs; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cs; a2 = 1 - al / A;
        break;
      }
      case Bq::Lowshelf: {
        const double k = 2.0 * std::sqrt(A) * (sn / 2.0) * std::numbers::sqrt2;
        b0 = A * ((A + 1) - (A - 1) * cs + k); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - k);
        a0 = (A + 1) + (A - 1) * cs + k; a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - k;
        break;
      }
      case Bq::Highshelf: {
        const double k = 2.0 * std::sqrt(A) * (sn / 2.0) * std::numbers::sqrt2;
        b0 = A * ((A + 1) + (A - 1) * cs + k); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - k);
        a0 = (A + 1) - (A - 1) * cs + k; a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - k;
        break;
      }
    }
    const double inv = 1.0 / a0;
    return { b0 * inv, b1 * inv, b2 * inv, a1 * inv, a2 * inv };
  }

  // complex response at frequency f
  std::complex<double> at(double f, double fs) const {
    const std::complex<double> z = std::polar(1.0, -kTau * f / fs), z2 = z * z;
    return (b0 + b1 * z + b2 * z2) / (1.0 + a1 * z + a2 * z2);
  }
  // magnitude in dB at frequency f
  double magDb(double f, double fs) const {
    const double m = std::abs(at(f, fs));
    return 20.0 * std::log10(m > 1e-12 ? m : 1e-12);
  }
};

// Transposed direct form II. Double state keeps low cutoffs clean at oversampled rates.
struct Biquad {
  BiquadCoefs c;
  double z1 = 0, z2 = 0;
  void reset() { z1 = z2 = 0; }
  void set(const BiquadCoefs& k) { c = k; }
  void set(Bq type, double f, double q, double gainDb, double fs) { c = BiquadCoefs::make(type, f, q, gainDb, fs); }
  inline double tick(double x) {
    const double y = c.b0 * x + z1;
    z1 = c.b1 * x - c.a1 * y + z2;
    z2 = c.b2 * x - c.a2 * y;
    return y;
  }
  void process(float* x, int n) {
    for (int i = 0; i < n; i++) x[i] = float(tick(x[i]));
  }
};

}  // namespace gx
