// 02 COMP - feed-forward compressor, 6 dB soft knee, parallel mix, no look-ahead.
// meters: 0 gain reduction peak (dB), 1 input peak
#include <algorithm>
#include <cmath>
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kThresh, kRatio, kAttack, kRelease, kLevel, kMix };
constexpr float kKnee = 6.0f;

class Comp final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "comp"; m.name = "Comp"; m.tag = "CP"; m.order = 20;
      m.params = {
        pLin("thresh", "Thresh", -50, 0, -24, Unit::dB, 0.5f),
        pLog("ratio", "Ratio", 1, 20, 4, Unit::Ratio),
        pLog("attack", "Attack", 0.1f, 100, 8, Unit::Ms),
        pLog("release", "Release", 10, 1000, 150, Unit::Ms),
        pLin("level", "Level", -6, 24, 6, Unit::dB, 0.5f),
        pLin("mix", "Mix", 0, 1, 1, Unit::Pct),
      };
      auto P = [](const char* n, float t, float r, float a, float rl, float lv, float mx) {
        return PresetDef{ n, { { "thresh", t }, { "ratio", r }, { "attack", a }, { "release", rl }, { "level", lv }, { "mix", mx } } };
      };
      m.presets = {
        P("Gentle", -20, 2, 15, 180, 3, 1),
        P("Squash", -32, 8, 1.5f, 90, 12, 1),
        P("Sustain", -38, 10, 4, 450, 15, 1),
        P("Parallel", -42, 12, 1, 120, 16, 0.5f),
        P("Funk Snap", -26, 5, 25, 70, 7, 1),
        P("Limiter", -8, 20, 0.2f, 60, 4, 1),
        P("Glue", -18, 3, 30, 250, 3, 1),
        P("Jangle", -30, 6, 12, 140, 10, 0.8f),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    for (auto* g : { &th_, &ra_, &at_, &rl_, &lv_, &mx_ }) g->setTime(0.01, s.tickRate);
    reset();
  }
  void reset() override {
    for (auto* g : { &th_, &ra_, &at_, &rl_, &lv_, &mx_ }) g->reset();
    y_ = 0;
  }
  void control(const float* p, Shared&) override {
    T_ = th_.next(p[kThresh]); R_ = ra_.next(p[kRatio]); mk_ = lv_.next(p[kLevel]); mix_ = mx_.next(p[kMix]);
    aA_ = float(std::exp(-1.0 / (fs_ * double(at_.next(p[kAttack])) / 1000.0)));
    aR_ = float(std::exp(-1.0 / (fs_ * double(rl_.next(p[kRelease])) / 1000.0)));
  }
  void process(float* l, float*, int n) override {
    float y = y_, mx = meter[0].load(std::memory_order_relaxed), pk = meter[1].load(std::memory_order_relaxed);
    const float slope = 1.0f / R_ - 1.0f;
    for (int i = 0; i < n; i++) {
      const float x = l[i], a = std::abs(x);
      if (a > pk) pk = a;
      const float xg = a > 1e-6f ? 20.0f * std::log10(a) : -120.0f, o = xg - T_;
      float yg;
      if (2 * o < -kKnee) yg = xg;
      else if (2 * std::abs(o) <= kKnee) yg = xg + slope * (o + kKnee / 2) * (o + kKnee / 2) / (2 * kKnee);
      else yg = T_ + o / R_;
      const float xl = xg - yg;
      y = xl > y ? aA_ * y + (1 - aA_) * xl : aR_ * y + (1 - aR_) * xl;
      if (y > mx) mx = y;
      const float g = std::pow(10.0f, (mk_ - y) * 0.05f);
      l[i] = x * (mix_ * g + (1 - mix_));
    }
    y_ = y;
    meter[0].store(mx, std::memory_order_relaxed);
    meter[1].store(pk, std::memory_order_relaxed);
  }

 private:
  double fs_ = 48000;
  Glide th_, ra_, at_, rl_, lv_, mx_;
  float T_ = -24, R_ = 4, mk_ = 6, mix_ = 1, aA_ = 0, aR_ = 0, y_ = 0;
};
}  // namespace

GX_MODULE(comp, Comp)
