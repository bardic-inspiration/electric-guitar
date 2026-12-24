// 025 PITCH - one shifted voice blended with the dry guitar: octaves, fifths, a whammy pinned at
// two octaves, a twelve-string shimmer, or a few cents of detune for a doubled sound.
#include <algorithm>
#include <cmath>
#include "core/biquad.h"
#include "core/pitchshift.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kShift, kFine, kTone, kMix };

class Pitch final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "pitch"; m.name = "Pitch"; m.tag = "PT"; m.order = 25;
      m.params = {
        pLin("shift", "Shift", -24, 24, 12, Unit::Semi, 1),
        pLin("fine", "Fine", -50, 50, 0, Unit::Cents, 1),
        pLin("tone", "Tone", 0, 1, 0.6f, Unit::Pct),
        pLin("mix", "Mix", 0, 1, 0.5f, Unit::Pct),
      };
      auto P = [](const char* n, float st, float fine, float tone, float mix) {
        return PresetDef{ n, { { "shift", st }, { "fine", fine }, { "tone", tone }, { "mix", mix } } };
      };
      m.presets = {
        P("Octave Up", 12, 0, 0.6f, 0.45f),
        P("Octave Down", -12, 0, 0.5f, 0.5f),
        P("12-String", 12, 6, 0.7f, 0.3f),
        P("Whammy +1", 12, 0, 0.75f, 1),
        P("Whammy +2", 24, 0, 0.7f, 1),
        P("Fifth Up", 7, 0, 0.6f, 0.4f),
        P("Fourth Down", -5, 0, 0.55f, 0.4f),
        P("Detune", 0, 12, 0.8f, 0.5f),
        P("Sub Synth", -12, 0, 0.25f, 0.6f),
        P("Organ", 12, 3, 0.4f, 0.5f),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    ps_.prepare(s.sr);
    ratio_.setTime(0.03, s.tickRate); lpF_.setTime(0.02, s.tickRate);
    dry_.setTime(0.015, s.tickRate); wet_.setTime(0.015, s.tickRate);
    reset();
  }
  void reset() override {
    ps_.reset(); ratio_.reset(); lpF_.reset(); dry_.reset(); wet_.reset();
    lp_.reset(); hp_.reset();
  }
  void control(const float* p, Shared& s) override {
    const float semis = p[kShift] + p[kFine] / 100.0f;
    ps_.setRatio(double(ratio_.next(std::pow(2.0f, semis / 12.0f))));
    lp_.set(Bq::Lowpass, lpF_.next(1200.0f * std::pow(10.0f, p[kTone])), -3, 0, fs_);
    hp_.set(Bq::Highpass, 70, -3, 0, fs_);
    const float mix = p[kMix];
    dry_.tick(std::cos(mix * float(kPi) / 2), s.ctrl);
    wet_.tick(std::sin(mix * float(kPi) / 2), s.ctrl);
  }
  void process(float* l, float*, int n) override {
    for (int i = 0; i < n; i++) {
      const float x = l[i];
      const float w = float(hp_.tick(lp_.tick(ps_.tick(x))));
      l[i] = x * dry_.step() + w * wet_.step();
    }
  }

 private:
  double fs_ = 48000;
  PitchShifter ps_;
  Biquad lp_, hp_;
  Glide ratio_, lpF_;
  Smooth dry_, wet_;
};
}  // namespace

GX_MODULE(pitch, Pitch)
