// 01 NOISE - noise gate with 6 dB of hysteresis and a 30 ms hold, no look-ahead.
// meters: 0 envelope peak, 1 gain, 2 open (0/1)
#include <algorithm>
#include <cmath>
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kThresh, kRelease, kDepth };

class Noise final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "noise"; m.name = "Noise"; m.tag = "NS"; m.order = 10; m.defaultOn = true;
      m.params = {
        pLin("thresh", "Thresh", -90, -20, -62, Unit::dB, 0.5f),
        pLog("release", "Release", 10, 1000, 120, Unit::Ms),
        pLin("depth", "Depth", 6, 90, 60, Unit::dB).f([](float v, const float*) {
          return std::string("\xE2\x88\x92") + std::to_string(int(std::lround(v))) + "dB";
        }),
      };
      m.presets = {
        { "Light",     { { "thresh", -72 }, { "release", 220 }, { "depth", 24 } } },
        { "Medium",    { { "thresh", -62 }, { "release", 120 }, { "depth", 60 } } },
        { "Heavy",     { { "thresh", -52 }, { "release", 80 },  { "depth", 80 } } },
        { "High Gain", { { "thresh", -48 }, { "release", 35 },  { "depth", 90 } } },
        { "Swell",     { { "thresh", -40 }, { "release", 400 }, { "depth", 90 } } },
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    for (auto* g : { &th_, &rl_, &dp_ }) g->setTime(0.01, s.tickRate);
    envRel_ = float(std::exp(-1.0 / (fs_ * 0.012)));
    atk_ = tcCoef(0.0006, fs_);
    holdN_ = float(fs_ * 0.03);
    reset();
  }
  void reset() override {
    th_.reset(); rl_.reset(); dp_.reset();
    env_ = 0; g_ = 1; hold_ = 0; open_ = false;
  }
  void control(const float* p, Shared&) override {
    thO_ = dbToLin(th_.next(p[kThresh]));
    thC_ = thO_ * 0.5f;
    floor_ = dbToLin(-dp_.next(p[kDepth]));
    rel_ = tcCoef(double(rl_.next(p[kRelease])) / 1000.0, fs_);
  }
  void process(float* l, float*, int n) override {
    float env = env_, g = g_, hold = hold_, pk = meter[0].load(std::memory_order_relaxed);
    bool open = open_;
    for (int i = 0; i < n; i++) {
      const float x = l[i], a = std::abs(x);
      env = a > env ? a : env * envRel_;
      if (env > pk) pk = env;
      if (env > thO_) { open = true; hold = holdN_; }
      else if (env < thC_) { if (hold > 0) hold--; else open = false; }
      const float target = open ? 1.0f : floor_;
      g += (target - g) * (target > g ? atk_ : rel_);
      l[i] = x * g;
    }
    env_ = env; g_ = g; hold_ = hold; open_ = open;
    meter[0].store(pk, std::memory_order_relaxed);
    meter[1].store(g, std::memory_order_relaxed);
    meter[2].store(open ? 1.0f : 0.0f, std::memory_order_relaxed);
  }

 private:
  double fs_ = 48000;
  Glide th_, rl_, dp_;
  float thO_ = 0, thC_ = 0, floor_ = 0, rel_ = 0, envRel_ = 0, atk_ = 0, holdN_ = 0;
  float env_ = 0, g_ = 1, hold_ = 0;
  bool open_ = false;
};
}  // namespace

GX_MODULE(noise, Noise)
