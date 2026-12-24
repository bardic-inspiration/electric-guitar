// 05 EQ - low shelf, sweepable mid, high shelf, output level.
#include <algorithm>
#include <cmath>
#include "core/biquad.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kLow, kMid, kFreq, kHigh, kLevel };

class Eq final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "eq"; m.name = "EQ"; m.tag = "EQ"; m.order = 50;
      m.params = {
        pLin("low", "Low", -12, 12, 0, Unit::dB, 0.5f),
        pLin("mid", "Mid", -12, 12, 0, Unit::dB, 0.5f),
        pLog("freq", "Freq", 200, 5000, 800, Unit::Hz),
        pLin("high", "High", -12, 12, 0, Unit::dB, 0.5f),
        pLin("level", "Level", -12, 12, 0, Unit::dB, 0.5f),
      };
      auto P = [](const char* n, float lo, float mid, float f, float hi, float lv) {
        return PresetDef{ n, { { "low", lo }, { "mid", mid }, { "freq", f }, { "high", hi }, { "level", lv } } };
      };
      m.presets = {
        P("Flat", 0, 0, 800, 0, 0),
        P("Scoop", 4, -7, 650, 4, 1),
        P("Mid Push", -1, 5, 900, 0, -2),
        P("Cut Through", -3, 4, 1600, 2, -1),
        P("Bright", -2, 0, 800, 6, -1),
        P("Warm", 3, 1, 400, -5, 0),
        P("Lo-Fi Radio", -12, 9, 1200, -12, -4),
        P("Twang", -4, 3, 2400, 5, -1),
        P("Thin Jangle", -7, 2, 3000, 4, 1),
        P("Dark", 1, -1, 2500, -8, 1),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    for (auto* g : { &lo_, &mid_, &f_, &hi_ }) g->setTime(0.02, s.tickRate);
    lvl_.setTime(0.02, s.tickRate);
    reset();
  }
  void reset() override {
    for (auto* g : { &lo_, &mid_, &f_, &hi_ }) g->reset();
    lvl_.reset();
    for (auto& b : b_) b.reset();
  }
  void control(const float* p, Shared& s) override {
    b_[0].set(Bq::Lowshelf, 110, 1, lo_.next(p[kLow]), fs_);
    b_[1].set(Bq::Peaking, f_.next(p[kFreq]), 0.9, mid_.next(p[kMid]), fs_);
    b_[2].set(Bq::Highshelf, 3200, 1, hi_.next(p[kHigh]), fs_);
    lvl_.tick(dbToLin(p[kLevel]), s.ctrl);
  }
  bool response(const float* p, const float* hz, float* db, int n, double fs) const override {
    const BiquadCoefs c[3] = { BiquadCoefs::make(Bq::Lowshelf, 110, 1, p[kLow], fs), BiquadCoefs::make(Bq::Peaking, p[kFreq], 0.9, p[kMid], fs),
                               BiquadCoefs::make(Bq::Highshelf, 3200, 1, p[kHigh], fs) };
    for (int i = 0; i < n; i++) db[i] = float(c[0].magDb(hz[i], fs) + c[1].magDb(hz[i], fs) + c[2].magDb(hz[i], fs)) + p[kLevel];
    return true;
  }
  void process(float* l, float*, int n) override {
    for (int i = 0; i < n; i++) l[i] = float(b_[2].tick(b_[1].tick(b_[0].tick(l[i]))) * lvl_.step());
  }

 private:
  double fs_ = 48000;
  Biquad b_[3];
  Glide lo_, mid_, f_, hi_;
  Smooth lvl_;
};
}  // namespace

GX_MODULE(eq, Eq)
