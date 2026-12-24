#include "param.h"
#include <cmath>
#include <cstdio>
#include "core/math.h"

namespace gx {

ParamDef pLin(std::string key, std::string label, float min, float max, float def, Unit unit, float step) {
  ParamDef p;
  p.key = std::move(key); p.label = std::move(label);
  p.min = min; p.max = max; p.def = def; p.unit = unit; p.step = step;
  return p;
}
ParamDef pLog(std::string key, std::string label, float min, float max, float def, Unit unit) {
  ParamDef p = pLin(std::move(key), std::move(label), min, max, def, unit, 0);
  p.log = true;
  return p;
}
ParamDef pOpt(std::string key, std::string label, std::vector<std::string> opts, int def) {
  ParamDef p;
  p.key = std::move(key); p.label = std::move(label);
  p.min = 0; p.max = float(opts.size() - 1); p.def = float(def); p.step = 1;
  p.opts = std::move(opts);
  return p;
}

float toNorm(const ParamDef& p, float v) {
  if (p.max <= p.min) return 0;
  const float n = p.log ? std::log(v / p.min) / std::log(p.max / p.min) : (v - p.min) / (p.max - p.min);
  return clamp(n, 0.0f, 1.0f);
}

float fit(const ParamDef& p, float v) {
  if (!std::isfinite(v)) return p.def;
  if (p.step > 0) v = p.min + std::round((v - p.min) / p.step) * p.step;
  return clamp(v, p.min, p.max);
}

float fromNorm(const ParamDef& p, float n) {
  n = clamp(n, 0.0f, 1.0f);
  return fit(p, p.log ? p.min * std::pow(p.max / p.min, n) : p.min + n * (p.max - p.min));
}

int optionIndex(const ParamDef& p, std::string_view name) {
  for (size_t i = 0; i < p.opts.size(); i++)
    if (p.opts[i] == name) return int(i);
  return -1;
}

namespace {
const char* kMinus = "\xE2\x88\x92";   // U+2212, the typographic minus the panel uses
std::string fixed(float v, int digits) {
  char b[48];
  std::snprintf(b, sizeof b, "%.*f", digits, double(v));
  return b;
}
std::string sign(float v) { return v > 0.0499f ? "+" : v < -0.0499f ? kMinus : ""; }
}  // namespace

std::string formatUnit(Unit u, float v) {
  const float a = std::abs(v);
  switch (u) {
    case Unit::dB:    return sign(v) + fixed(a, a < 10 ? 1 : 0) + "dB";
    case Unit::Ms:    return v < 10 ? fixed(v, 1) + "ms" : v < 1000 ? fixed(std::round(v), 0) + "ms" : fixed(v / 1000, 2) + "s";
    case Unit::Sec:   return fixed(v, 1) + "s";
    case Unit::Hz:    return v < 1 ? fixed(v, 2) + "Hz" : v < 10 ? fixed(v, 1) + "Hz" : v < 1000 ? fixed(std::round(v), 0) + "Hz"
                             : fixed(v / 1000, v < 10000 ? 1 : 0) + "k";
    case Unit::Pct:   return fixed(std::round(v * 100), 0) + "%";
    case Unit::BiPct: return sign(v) + fixed(std::round(a * 100), 0) + "%";
    case Unit::Ratio: return fixed(v, v < 10 ? 1 : 0) + ":1";
    case Unit::Q:     return "Q" + fixed(v, 1);
    case Unit::Bpm:   return fixed(std::round(v), 0);
    case Unit::Semi:  return (v > 0.5f ? "+" : v < -0.5f ? kMinus : "") + fixed(std::round(a), 0) + "st";
    case Unit::Cents: return (v > 0.5f ? "+" : v < -0.5f ? kMinus : "") + fixed(std::round(a), 0) + "c";
    case Unit::None:  break;
  }
  const float r = std::round(v * 100) / 100;
  std::string s = fixed(r, 2);
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}

std::string show(const ParamDef& p, float v, const float* all) {
  if (p.fmt) return p.fmt(v, all);
  if (p.isChoice()) return p.opts[size_t(clamp(int(std::lround(v)), 0, int(p.opts.size()) - 1))];
  return formatUnit(p.unit, v);
}

}  // namespace gx
