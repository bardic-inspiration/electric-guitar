// 03 FILTER - envelope / LFO swept state-variable filter: auto-wah, synth sweeps, cocked wah.
// meters: 0 current cutoff (Hz)
#include <algorithm>
#include <cmath>
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kMode, kFreq, kReso, kEnv, kRate, kDepth };

class Filter final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "filter"; m.name = "Filter"; m.tag = "FL"; m.order = 30;
      m.params = {
        pOpt("mode", "Mode", { "LP", "BP", "HP", "WAH" }, 1),
        pLog("freq", "Freq", 60, 3000, 300, Unit::Hz),
        pLog("reso", "Reso", 0.5f, 12, 4, Unit::Q),
        pLin("env", "Env", -1, 1, 0.6f, Unit::BiPct),
        pLog("rate", "Rate", 0.05f, 10, 1, Unit::Hz).d([](const float* v) { return v[kDepth] < 0.005f; }),
        pLin("depth", "LFO", 0, 1, 0, Unit::Pct),
      };
      auto P = [](const char* n, float mode, float f, float q, float env, float rate, float depth) {
        return PresetDef{ n, { { "mode", mode }, { "freq", f }, { "reso", q }, { "env", env }, { "rate", rate }, { "depth", depth } } };
      };
      m.presets = {
        P("Auto-Wah", 1, 320, 5, 0.7f, 1, 0),
        P("Funk Quack", 3, 260, 6, 0.85f, 1, 0),
        P("Synth Sweep", 0, 120, 8, 0.9f, 1, 0),
        P("Down Sweep", 1, 1500, 5, -0.75f, 1, 0),
        P("Cocked Wah", 3, 900, 5, 0, 1, 0),
        P("Slow LFO", 0, 300, 5, 0, 0.25f, 0.75f),
        P("Throb", 1, 500, 3, 0, 4, 0.5f),
        P("Tone Rolled Off", 0, 720, 2.2f, 0.12f, 1, 0),
        P("Slow Wah", 3, 420, 3.5f, 0.35f, 0.18f, 0.35f),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    for (auto* g : { &fr_, &q_, &en_, &ra_, &de_ }) g->setTime(0.01, s.tickRate);
    fr_.setTime(0.005, s.tickRate);
    atk_ = tcCoef(0.002, fs_); rel_ = tcCoef(0.09, fs_); sm_ = tcCoef(0.02, fs_);
    reset();
  }
  void reset() override {
    for (auto* g : { &fr_, &q_, &en_, &ra_, &de_ }) g->reset();
    s1_ = s2_ = 0; e_ = 0; ph_ = 0; bo_ = -1;
  }
  void control(const float* p, Shared&) override {
    mode_ = int(p[kMode] + 0.5f);
    const float q = q_.next(p[kReso]);
    k_ = 1.0f / q;
    target_ = std::log2(fr_.next(p[kFreq]));
    if (bo_ < 0) bo_ = target_;
    dph_ = kTau * double(ra_.next(p[kRate])) / fs_;
    depth_ = de_.next(p[kDepth]) * 3.0f;
    envAmt_ = en_.next(p[kEnv]) * 4.0f;
    comp_ = mode_ == 0 ? 1.0f / std::sqrt(std::max(1.0f, q * 0.7f)) : 1.0f;
  }
  void process(float* l, float*, int n) override {
    const float nyq = float(fs_ * 0.45), k = k_;
    const double piFs = kPi / fs_;
    float e = e_, bo = bo_, fc = 0;
    double s1 = s1_, s2 = s2_, ph = ph_;
    for (int i = 0; i < n; i++) {
      bo += (target_ - bo) * sm_;
      const float x = l[i], a = std::abs(x);
      e += (a - e) * (a > e ? atk_ : rel_);
      ph += dph_;
      if (ph > kTau) ph -= kTau;
      const float lvl = std::min(1.5f, std::sqrt(e * 3.0f));
      fc = std::pow(2.0f, bo + envAmt_ * lvl + depth_ * (0.5f - 0.5f * std::cos(float(ph))));
      if (fc > nyq) fc = nyq; else if (fc < 20) fc = 20;
      const double g = std::tan(piFs * fc), a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
      const double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
      s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
      l[i] = float(mode_ == 0 ? v2 * comp_ : mode_ == 1 ? 1.6 * k * v1 : mode_ == 2 ? x - k * v1 - v2 : 1.8 * (k * v1 + 0.12 * v2));
    }
    e_ = e; ph_ = ph; bo_ = bo; s1_ = s1; s2_ = s2;
    meter[0].store(fc, std::memory_order_relaxed);
  }

 private:
  double fs_ = 48000, s1_ = 0, s2_ = 0;
  Glide fr_, q_, en_, ra_, de_;
  int mode_ = 1;
  float k_ = 0.25f, target_ = 8, depth_ = 0, envAmt_ = 0, comp_ = 1;
  double ph_ = 0, dph_ = 0;
  float atk_ = 0, rel_ = 0, sm_ = 0, e_ = 0, bo_ = -1;
};
}  // namespace

GX_MODULE(filter, Filter)
