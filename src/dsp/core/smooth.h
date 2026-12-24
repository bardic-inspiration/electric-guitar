// Parameter smoothing. Modules are told their parameters at control rate (one tick every
// Shared::ctrl samples). A Glide is a one-pole that steps once per tick; a Smooth adds a per-sample
// linear ramp between ticks, for values that scale audio directly. The first tick after reset()
// jumps straight to the target so a module never fades in from stale values.
#pragma once
#include "math.h"

namespace gx {

struct Glide {
  float v = 0, k = 1;
  bool primed = false;
  void setTime(double seconds, double tickRate) { k = tcCoef(seconds, tickRate); }
  void reset() { primed = false; }
  float next(float target) {
    if (!primed) { v = target; primed = true; }
    else v += (target - v) * k;
    return v;
  }
};

struct Smooth {
  Glide g;
  float cur = 0, inc = 0;
  void setTime(double seconds, double tickRate) { g.setTime(seconds, tickRate); }
  void reset() { g.reset(); inc = 0; }
  // call once per control tick
  void tick(float target, int ctrl) {
    const bool first = !g.primed;
    const float t = g.next(target);
    if (first) { cur = t; inc = 0; }
    else inc = (t - cur) / float(ctrl);
  }
  // call once per sample
  float step() { cur += inc; return cur; }
  bool moving() const { return inc != 0.0f; }
};

}  // namespace gx
