// The passive bass / mid / treble network found in most guitar amplifiers (Fender, Marshall, Vox
// are the same circuit with different parts). Closed-form transfer function after Yeh and Smith,
// "Discretization of the '59 Fender Bassman Tone Stack" (DAFx 2006), discretised with the bilinear
// transform. The controls interact and never go flat, which is most of what makes one amp's EQ
// sound unlike another's. tests/ checks the closed form against a nodal analysis of the circuit.
//
//   in --C1--A--(1-t)R1--OUT--tR1--B--lR2--M--(1-m)R3--W--mR3--gnd
//   in --R4--C--C2--B          C--C3--W
#pragma once
#include <complex>
#include "math.h"

namespace gx {

struct ToneStackParts {
  double R1, R2, R3, R4;   // treble pot, bass pot, mid pot, slope resistor (ohms)
  double C1, C2, C3;       // treble, bass, mid capacitors (farads)
};

// s-domain: H(s) = (b1 s + b2 s^2 + b3 s^3) / (1 + a1 s + a2 s^2 + a3 s^3); t, m, l are pot positions 0..1
inline void toneStackAnalog(const ToneStackParts& c, double t, double m, double l, double b[4], double a[4]) {
  const double R1 = c.R1, R2 = c.R2, R3 = c.R3, R4 = c.R4, C1 = c.C1, C2 = c.C2, C3 = c.C3;
  b[0] = 0;
  b[1] = t * C1 * R1 + m * C3 * R3 + l * (C1 * R2 + C2 * R2) + (C1 * R3 + C2 * R3);
  b[2] = t * (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
       + m * (C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
       + l * (C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4) + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3)
       + (C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4);
  b[3] = l * m * (C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4)
       - m * m * (C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4)
       + m * (C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4)
       + t * C1 * C2 * C3 * R1 * R3 * R4 - t * m * C1 * C2 * C3 * R1 * R3 * R4 + t * l * C1 * C2 * C3 * R1 * R2 * R4;
  a[0] = 1;
  a[1] = (C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4) + m * C3 * R3 + l * (C1 * R2 + C2 * R2);
  a[2] = m * (C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
       + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
       + l * (C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4)
       + (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 + C1 * C3 * R3 * R4 + C2 * C3 * R3 * R4);
  a[3] = l * m * (C1 * C2 * C3 * R1 * R2 * R3 + C1 * C2 * C3 * R2 * R3 * R4)
       - m * m * (C1 * C2 * C3 * R1 * R3 * R3 + C1 * C2 * C3 * R3 * R3 * R4)
       + m * (C1 * C2 * C3 * R3 * R3 * R4 + C1 * C2 * C3 * R1 * R3 * R3 - C1 * C2 * C3 * R1 * R3 * R4)
       + l * C1 * C2 * C3 * R1 * R2 * R4 + C1 * C2 * C3 * R1 * R3 * R4;
}

inline double toneStackAnalogDb(const ToneStackParts& c, double t, double m, double l, double hz) {
  double b[4], a[4];
  toneStackAnalog(c, t, m, l, b, a);
  const std::complex<double> s(0, kTau * hz), s2 = s * s, s3 = s2 * s;
  const double mag = std::abs((b[1] * s + b[2] * s2 + b[3] * s3) / (a[0] + a[1] * s + a[2] * s2 + a[3] * s3));
  return 20.0 * std::log10(mag > 1e-12 ? mag : 1e-12);
}

struct ToneStack {
  double B[4] = { 1, 0, 0, 0 }, A[4] = { 1, 0, 0, 0 };
  double z0 = 0, z1 = 0, z2 = 0;
  void reset() { z0 = z1 = z2 = 0; }

  void set(const ToneStackParts& parts, double t, double m, double l, double fs, double gain = 1.0) {
    double b[4], a[4];
    toneStackAnalog(parts, clamp(t, 0.0, 1.0), clamp(m, 0.0, 1.0), clamp(l, 0.0, 1.0), b, a);
    const double c = 2.0 * fs, c2 = c * c, c3 = c2 * c;
    const double b1 = b[1] * c, b2 = b[2] * c2, b3 = b[3] * c3, a1 = a[1] * c, a2 = a[2] * c2, a3 = a[3] * c3;
    const double A0 = a[0] + a1 + a2 + a3, inv = 1.0 / A0;
    B[0] = (b1 + b2 + b3) * inv * gain;
    B[1] = (b1 - b2 - 3 * b3) * inv * gain;
    B[2] = (-b1 - b2 + 3 * b3) * inv * gain;
    B[3] = (-b1 + b2 - b3) * inv * gain;
    A[0] = 1;
    A[1] = (3 * a[0] + a1 - a2 - 3 * a3) * inv;
    A[2] = (3 * a[0] - a1 - a2 + 3 * a3) * inv;
    A[3] = (a[0] - a1 + a2 - a3) * inv;
  }
  inline double tick(double x) {
    const double y = B[0] * x + z0;
    z0 = B[1] * x - A[1] * y + z1;
    z1 = B[2] * x - A[2] * y + z2;
    z2 = B[3] * x - A[3] * y;
    return y;
  }
  double magDb(double hz, double fs) const {
    const std::complex<double> z = std::polar(1.0, -kTau * hz / fs), z2 = z * z, z3 = z2 * z;
    const double mag = std::abs((B[0] + B[1] * z + B[2] * z2 + B[3] * z3) / (A[0] + A[1] * z + A[2] * z2 + A[3] * z3));
    return 20.0 * std::log10(mag > 1e-12 ? mag : 1e-12);
  }
};

}  // namespace gx
