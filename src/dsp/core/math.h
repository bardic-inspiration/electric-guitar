// Small maths helpers shared by the whole signal path.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace gx {

inline constexpr double kPi = std::numbers::pi;
inline constexpr double kTau = 2.0 * std::numbers::pi;

template <class T> constexpr T clamp(T x, T lo, T hi) { return x < lo ? lo : x > hi ? hi : x; }
inline float dbToLin(float d) { return std::pow(10.0f, d * 0.05f); }
inline float linToDb(float x) { return 20.0f * std::log10(x > 1e-9f ? x : 1e-9f); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// One-pole coefficient: moving a fraction k of the way to the target every step reaches
// 63 % after `seconds`.
inline float tcCoef(double seconds, double rate) { return float(1.0 - std::exp(-1.0 / (seconds * rate))); }

inline bool finite(float x) { return std::isfinite(x); }

}  // namespace gx
