// Parameter model. A parameter is described in real units (dB, ms, Hz ...); knobs and hosts work
// in a normalised 0..1 space that toNorm/fromNorm map to and from. Same contract as the web
// version's GX.param, so keys, ranges and option indices are interchangeable with js/modules/*.js.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace gx {

enum class Unit : unsigned char { None, dB, Ms, Sec, Hz, Pct, BiPct, Ratio, Q, Bpm, Semi, Cents };

struct ParamDef {
  std::string key, label;
  float min = 0, max = 1, def = 0;
  Unit unit = Unit::None;
  bool log = false;
  float step = 0;                      // 0 = continuous
  std::vector<std::string> opts;       // non-empty: stepped choice, value is the index

  // Optional hooks. `all` points at the owning module's parameter values, in declaration order.
  using Fmt = std::string (*)(float v, const float* all);
  using Lab = const char* (*)(const float* all);
  using Dim = bool (*)(const float* all);
  Fmt fmt = nullptr;   // custom value text
  Lab lab = nullptr;   // label that depends on other parameters
  Dim dim = nullptr;   // greyed out when irrelevant

  bool isChoice() const { return !opts.empty(); }
  bool bipolar() const { return !log && min < 0 && max > 0; }

  ParamDef& f(Fmt fn) { fmt = fn; return *this; }
  ParamDef& l(Lab fn) { lab = fn; return *this; }
  ParamDef& d(Dim fn) { dim = fn; return *this; }
};

// Builders, so a module's parameter table reads like the web version's.
ParamDef pLin(std::string key, std::string label, float min, float max, float def, Unit unit = Unit::None, float step = 0);
ParamDef pLog(std::string key, std::string label, float min, float max, float def, Unit unit = Unit::None);
ParamDef pOpt(std::string key, std::string label, std::vector<std::string> opts, int def = 0);

float toNorm(const ParamDef& p, float v);
float fromNorm(const ParamDef& p, float n);
float fit(const ParamDef& p, float v);                                   // snap to step, clamp to range
std::string show(const ParamDef& p, float v, const float* all = nullptr); // value as the panel prints it
std::string formatUnit(Unit u, float v);
int optionIndex(const ParamDef& p, std::string_view name);                // -1 if not an option

}  // namespace gx
