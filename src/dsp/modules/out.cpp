// 11 OUT - master volume and the per-patch level trim. Metering, the safety limiter and mute
// live in the engine, after the metronome joins the signal.
#include <algorithm>
#include <cmath>
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kVol, kTrim };

class Out final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "out"; m.name = "Output"; m.tag = "OUT"; m.kind = Kind::Out; m.order = 100; m.stereo = true;
      m.params = {
        pLin("vol", "Volume", -60, 6, -3, Unit::dB, 0.5f).f([](float v, const float*) {
          return v <= -59.9f ? std::string("\xE2\x88\x92\xE2\x88\x9E") : formatUnit(Unit::dB, v);
        }),
        pLin("trim", "Patch", -18, 18, 0, Unit::dB, 0.5f),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override { g_.setTime(0.02, s.tickRate); reset(); }
  void reset() override { g_.reset(); }
  void control(const float* p, Shared& s) override {
    g_.tick(p[kVol] <= -59.9f ? 0.0f : dbToLin(p[kVol] + p[kTrim]), s.ctrl);
  }
  void process(float* l, float* r, int n) override {
    for (int i = 0; i < n; i++) { const float g = g_.step(); l[i] *= g; r[i] *= g; }
  }

 private:
  Smooth g_;
};
}  // namespace

GX_MODULE(out, Out)
