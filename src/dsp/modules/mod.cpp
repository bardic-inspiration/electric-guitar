// 07 MOD - chorus, flanger, phaser, vibrato, tremolo / auto-pan and a double-tracker, in one
// stereo module with cubic-interpolated delay lines, sample-accurate feedback and click-free
// type changes (the effect fades to dry, switches, fades back).
#include <algorithm>
#include <cmath>
#include "core/delayline.h"
#include "core/rng.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kType, kRate, kDepth, kFdbk, kMix };
enum { tChorus, tFlange, tPhaser, tVibrato, tTrem, tDouble };
constexpr float TAU = float(kTau), PI = float(kPi);

// slow random walk between -1 and 1: a new target every cycle, eased, for human-sounding drift
struct Drift {
  Rng rng;
  float a = 0, b = 0, ph = 1;
  explicit Drift(uint32_t seed) : rng(seed) {}
  void reset(uint32_t seed) { rng = Rng(seed); a = 0; b = rng.bi(); ph = 0; }
  float next(float inc) {
    ph += inc;
    if (ph >= 1) { ph -= 1; a = b; b = rng.bi(); }
    const float t = ph * ph * (3 - 2 * ph);
    return a + (b - a) * t;
  }
};

class Mod final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "mod"; m.name = "Mod"; m.tag = "MD"; m.order = 70; m.stereo = true;
      m.params = {
        pOpt("type", "Type", { "CHORUS", "FLANGE", "PHASER", "VIBRATO", "TREM", "DOUBLE" }, 0),
        pLog("rate", "Rate", 0.05f, 12, 0.8f, Unit::Hz),
        pLin("depth", "Depth", 0, 1, 0.5f, Unit::Pct),
        pLin("fdbk", "Fdbk", 0, 1, 0, Unit::Pct)
          .l([](const float* v) { const int t = int(v[kType] + 0.5f); return t == tTrem ? "Shape" : t == tDouble ? "Time" : "Fdbk"; })
          .d([](const float* v) { return int(v[kType] + 0.5f) == tVibrato; }),
        pLin("mix", "Mix", 0, 1, 0.5f, Unit::Pct)
          .l([](const float* v) { const int t = int(v[kType] + 0.5f); return t == tTrem ? "Spread" : t == tDouble ? "Width" : "Mix"; }),
      };
      auto P = [](const char* n, float type, float rate, float depth, float fb, float mix) {
        return PresetDef{ n, { { "type", type }, { "rate", rate }, { "depth", depth }, { "fdbk", fb }, { "mix", mix } } };
      };
      m.presets = {
        P("Chorus", 0, 0.8f, 0.45f, 0, 0.5f),
        P("Deep Chorus", 0, 0.35f, 0.85f, 0.2f, 0.55f),
        P("Flanger", 1, 0.25f, 0.7f, 0.55f, 0.5f),
        P("Jet Flanger", 1, 0.12f, 1, 0.85f, 0.5f),
        P("Phaser", 2, 0.6f, 0.6f, 0.3f, 0.5f),
        P("Slow Phaser", 2, 0.15f, 0.8f, 0.6f, 0.5f),
        P("Vibrato", 3, 5.5f, 0.35f, 0, 1),
        P("Tremolo", 4, 5, 0.6f, 0.1f, 0),
        P("Chop Trem", 4, 7, 1, 0.9f, 0),
        P("Auto-Pan", 4, 1.2f, 0.8f, 0.2f, 1),
        P("Double Track", 5, 0.6f, 0.5f, 0.4f, 0.9f),
        P("Wide Stack", 5, 0.35f, 0.8f, 0.7f, 1),
        P("Glass Chorus", 0, 0.55f, 0.3f, 0, 0.42f),
        P("Soft Flange", 1, 0.3f, 0.45f, 0.25f, 0.4f),
        P("Amp Trem", 4, 4.2f, 0.45f, 0, 0),
      };
      return m;
    }();
    return i;
  }

  void prepare(const Shared& s) override {
    fs_ = float(s.sr);
    buf_[0].resize(int(0.06 * s.sr)); buf_[1].resize(int(0.06 * s.sr));
    for (auto* g : { &ra_, &de_, &fb_, &mx_ }) g->setTime(0.01, s.tickRate);
    xfStep_ = 1.0f / (fs_ * 0.012f);
    reset();
  }
  void reset() override {
    for (auto* g : { &ra_, &de_, &fb_, &mx_ }) g->reset();
    buf_[0].clear(); buf_[1].clear();
    for (auto& a : ap_) for (float& v : a) v = 0;
    y_[0] = y_[1] = 0; ph_ = 0; type_ = -1; xf_ = 1;
    dr_[0].reset(0x1234567u); dr_[1].reset(0x89ABCDEu);
  }
  int latency() const override { return type_ == tVibrato && mix_ > 0.5f ? int((0.0005f + depth_ * 0.0025f) * fs_ + 0.5f) : 0; }

  void control(const float* p, Shared&) override {
    want_ = clamp(int(p[kType] + 0.5f), 0, 5);
    if (type_ < 0) type_ = want_;
    rate_ = ra_.next(p[kRate]); depth_ = de_.next(p[kDepth]); fbk_ = fb_.next(p[kFdbk]); mix_ = mx_.next(p[kMix]);
    dph_ = kTau * double(rate_) / double(fs_);
    wg_ = std::sin(mix_ * PI / 2); dg_ = std::cos(mix_ * PI / 2);
  }

  void process(float* L, float* R, int n) override {
    const float fs = fs_, depth = depth_, fb = fbk_, mix = mix_, wg = wg_, dg = dg_;
    for (int i = 0; i < n; i++) {
      if (want_ != type_) {
        xf_ -= xfStep_;
        if (xf_ <= 0) { xf_ = 0; type_ = want_; for (auto& a : ap_) for (float& v : a) v = 0; y_[0] = y_[1] = 0; }
      } else if (xf_ < 1) {
        xf_ = std::min(1.0f, xf_ + xfStep_);
      }
      const int t = type_;
      ph_ += dph_;
      if (ph_ >= kTau) ph_ -= kTau;
      const float ph = float(ph_), xL = L[i], xR = R[i];
      float eL, eR, wL = 0, wR = 0, fbk = 0;
      if (t == tTrem) {                                    // fdbk = shape, mix = stereo spread
        const float sh = 1 + fb * 14, nrm = std::tanh(sh);
        const float lL = std::tanh(std::sin(ph) * sh) / nrm, lR = std::tanh(std::sin(ph + mix * PI) * sh) / nrm;
        const float mk = 1 + depth * 0.3f;
        eL = xL * (1 - depth * (0.5f - 0.5f * lL)) * mk; eR = xR * (1 - depth * (0.5f - 0.5f * lR)) * mk;
      } else if (t == tPhaser) {                           // six all-pass stages with regeneration
        const float yL = phase(0, xL, 0.5f + 0.5f * std::sin(ph), depth, fb), yR = phase(1, xR, 0.5f + 0.5f * std::sin(ph + PI / 2), depth, fb);
        eL = dg * xL + wg * yL; eR = dg * xR + wg * yR;
      } else if (t == tDouble) {                           // left stays dry, right is a second take: later, drifting
        const float inc = rate_ / fs;
        const float dR = 0.008f + fb * 0.032f + depth * 0.0035f * dr_[1].next(inc * 0.77f);
        const float dL = 0.0045f + depth * 0.0015f * dr_[0].next(inc);
        wL = buf_[0].cubic(dL * fs); wR = buf_[1].cubic(dR * fs);
        eL = xL * (1 - 0.25f * wg) + 0.25f * wg * wL;
        eR = dg * xR + wg * wR;
      } else {                                             // delay-line types
        float dL, dR;
        if (t == tChorus) {
          dL = 0.012f + depth * 0.004f * std::sin(ph); dR = 0.012f + depth * 0.004f * std::sin(ph + PI / 2); fbk = fb * 0.6f;
        } else if (t == tFlange) {
          dL = 0.00025f + depth * 0.006f * (0.5f + 0.5f * tri(ph)); dR = 0.00025f + depth * 0.006f * (0.5f + 0.5f * tri(ph + PI / 2)); fbk = fb * 0.92f;
        } else {                                           // vibrato: as short as the sweep allows
          const float A = depth * 0.0025f;
          dL = dR = 0.0005f + A + A * std::sin(ph);
        }
        wL = buf_[0].cubic(dL * fs); wR = buf_[1].cubic(dR * fs);
        eL = dg * xL + wg * wL; eR = dg * xR + wg * wR;
      }
      buf_[0].write(xL + fbk * wL); buf_[1].write(xR + fbk * wR);
      const float k = xf_;
      L[i] = xL + (eL - xL) * k; R[i] = xR + (eR - xR) * k;
    }
  }

 private:
  static float tri(float p) {
    float u = p / TAU;
    u -= std::floor(u);
    return 1 - 2 * std::abs(u * 2 - 1);
  }
  float phase(int c, float x, float s, float depth, float fb) {
    const float lo = 180, hi = lo * std::pow(2.0f, 1 + depth * 4.5f), fc = std::min(lo * std::pow(hi / lo, s), fs_ * 0.45f);
    const float t = std::tan(PI * fc / fs_), a = (t - 1) / (t + 1);
    float v = x + fb * 0.8f * y_[c];
    for (float& st : ap_[c]) { const float y = a * v + st; st = v - a * y; v = y; }
    y_[c] = v;
    return v;
  }

  float fs_ = 48000, xfStep_ = 0;
  DelayLine buf_[2];
  float ap_[2][6] = {};
  float y_[2] = {};
  double ph_ = 0, dph_ = 0;      // double: a float phase accumulator runs measurably off-rate
  float xf_ = 1;
  int type_ = -1, want_ = 0;
  Glide ra_, de_, fb_, mx_;
  float rate_ = 0.8f, depth_ = 0.5f, fbk_ = 0, mix_ = 0.5f, wg_ = 0.7f, dg_ = 0.7f;
  Drift dr_[2] = { Drift(1), Drift(2) };
};
}  // namespace

GX_MODULE(mod, Mod)
