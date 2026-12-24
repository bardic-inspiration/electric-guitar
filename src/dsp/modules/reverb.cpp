// 09 REVERB - room / hall / plate / spring / shimmer, all computed live (no impulse responses),
// so decay and tone move smoothly under your hands and nothing is delayed or recalculated.
//   room, hall, plate: early reflections into an 8-line feedback delay network. Input diffusion
//     sets how fast the tail builds; each line loses highs faster than lows.
//   spring: three springs, each a loop through a long chain of all-pass filters. The chain delays
//     high frequencies more than low ones, which is the "drip" of a real tank.
//   shimmer: the hall, with part of its output fed back an octave up.
// Bypass closes the send; the tail rings out.
#include <algorithm>
#include <cmath>
#include <array>
#include "core/biquad.h"
#include "core/delayline.h"
#include "core/pitchshift.h"
#include "core/rng.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kType, kDecay, kPre, kTone, kMix };
enum { tRoom, tHall, tPlate, tSpring, tShimmer };
constexpr int kLines = 8, kDiff = 4, kMaxTaps = 26;

struct Cfg {
  float lines[kLines];   // ms
  float diff[kDiff];     // input diffuser lengths (ms)
  float diffG;
  float bright;          // how open the tail starts
  float hf;              // high-frequency decay relative to the nominal decay
  float er; int erN; float erSpan;   // early reflections: level, count, spread (s)
  float mod;             // delay modulation depth (ms)
  float gain;            // level calibration
};
const Cfg kCfg[5] = {
  { { 11.3f, 14.9f, 17.3f, 20.9f, 24.1f, 27.7f, 31.9f, 36.7f }, { 1.9f, 3.1f, 4.7f, 6.3f }, 0.55f, 0.55f, 1.0f, 1.0f, 16, 0.030f, 0.06f, 1.0f },
  { { 29.7f, 37.1f, 41.9f, 47.3f, 53.9f, 61.7f, 71.3f, 82.1f }, { 7.1f, 11.3f, 17.9f, 26.3f }, 0.68f, 0.45f, 0.9f, 0.6f, 26, 0.085f, 0.28f, 1.0f },
  { { 13.1f, 16.7f, 19.9f, 23.3f, 27.1f, 31.3f, 35.9f, 40.7f }, { 2.3f, 3.7f, 5.9f, 8.9f }, 0.7f, 0.9f, 1.35f, 0.0f, 0, 0.0f, 0.2f, 1.0f },
  { { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0 }, 0, 0.45f, 1.0f, 0.0f, 0, 0.0f, 0.0f, 1.0f },
  { { 29.7f, 37.1f, 41.9f, 47.3f, 53.9f, 61.7f, 71.3f, 82.1f }, { 7.1f, 11.3f, 17.9f, 26.3f }, 0.68f, 0.6f, 1.0f, 0.0f, 0, 0.0f, 0.3f, 0.85f },
};

struct Allpass {
  DelayLine d;
  int len = 1;
  float g = 0.6f;
  inline float tick(float x) {
    const float z = d.at(len), y = z - g * x;
    d.write(x + g * y);
    return y;
  }
};

struct Spring {
  static constexpr int kStages = 40, kMaxStretch = 24;
  float st[kStages][kMaxStretch] = {};
  int stretch = 6, idx = 0;
  float a = 0.62f, lp = 0, fb = 0, loop = 100, wob = 0;
  DelayLine dl;
  void clear() {
    for (auto& s : st) for (float& v : s) v = 0;
    dl.clear(); lp = fb = 0; idx = 0;
  }
  inline float tick(float in, float g, float lossK, float dWob) {
    float v = in + fb;
    for (auto& s : st) { const float y = a * v + s[idx]; s[idx] = v - a * y; v = y; }
    if (++idx >= stretch) idx = 0;
    lp += lossK * (v - lp);
    dl.write(lp);
    wob += dWob; if (wob > float(kTau)) wob -= float(kTau);
    fb = g * dl.linear(double(loop) + 1.5 * std::sin(wob));
    return v;
  }
};

class Reverb final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "reverb"; m.name = "Reverb"; m.tag = "RV"; m.order = 90; m.defaultOn = true; m.stereo = true; m.tails = true;
      m.params = {
        pOpt("type", "Type", { "ROOM", "HALL", "PLATE", "SPRING", "SHIMMER" }, 0),
        pLog("decay", "Decay", 0.2f, 10, 1.2f, Unit::Sec),
        pLin("pre", "Pre", 0, 150, 10, Unit::Ms, 1),
        pLin("tone", "Tone", 0, 1, 0.55f, Unit::Pct),
        pLin("mix", "Mix", 0, 1, 0.22f, Unit::Pct),
      };
      auto P = [](const char* n, float type, float decay, float pre, float tone, float mix) {
        return PresetDef{ n, { { "type", type }, { "decay", decay }, { "pre", pre }, { "tone", tone }, { "mix", mix } } };
      };
      m.presets = {
        P("Small Room", 0, 0.6f, 4, 0.5f, 0.2f),
        P("Studio", 0, 1.1f, 10, 0.6f, 0.22f),
        P("Hall", 1, 2.6f, 25, 0.5f, 0.28f),
        P("Cathedral", 1, 7, 45, 0.4f, 0.35f),
        P("Plate", 2, 1.8f, 12, 0.7f, 0.25f),
        P("Spring", 3, 2.2f, 0, 0.55f, 0.3f),
        P("Ambient", 1, 9.5f, 70, 0.35f, 0.5f),
        P("Shimmer", 4, 6, 40, 0.5f, 0.4f),
        P("Dark Hall", 1, 4, 30, 0.2f, 0.32f),
        P("Surf Spring", 3, 2.8f, 0, 0.7f, 0.42f),
        P("Tight Plate", 2, 0.9f, 0, 0.6f, 0.18f),
        P("Wash", 2, 6, 20, 0.45f, 0.55f),
      };
      return m;
    }();
    return i;
  }

  void prepare(const Shared& s) override {
    fs_ = float(s.sr);
    pre_.resize(int(0.26 * s.sr));
    for (auto& l : line_) l.resize(int(0.09 * s.sr));
    for (auto& d : diff_) d.d.resize(int(0.03 * s.sr));
    for (auto& sp : spring_) sp.dl.resize(int(0.06 * s.sr));
    shifter_.prepare(s.sr);
    for (auto* g : { &decay_, &tone_, &preT_ }) g->setTime(0.03, s.tickRate);
    for (auto* g : { &send_, &wet_, &fade_ }) g->setTime(0.02, s.tickRate);
    send_.setTime(0.01, s.tickRate); fade_.setTime(0.01, s.tickRate);
    reset();
  }
  void reset() override {
    for (auto* g : { &decay_, &tone_, &preT_ }) g->reset();
    for (auto* g : { &send_, &wet_, &fade_ }) g->reset();
    type_ = -1; quiet_ = 1e9f;
    clearTank();
  }
  void setActive(bool on) override { active_ = on; if (on) quiet_ = 0; }
  bool silent() const override { return !active_ && quiet_ > 0.4f * fs_; }

  void control(const float* p, Shared& s) override {
    const int want = clamp(int(p[kType] + 0.5f), 0, 4);
    if (type_ < 0) configure(want);
    float target = 1;
    if (want != type_) {                // a different space: fade out, rebuild the tank, fade in
      target = 0;
      if (fade_.cur < 0.01f) { clearTank(); configure(want); }
    }
    fade_.tick(target, s.ctrl);
    const Cfg& c = kCfg[type_];
    const float decay = decay_.next(p[kDecay]), tone = tone_.next(p[kTone]);
    preN_ = preT_.next(p[kPre]) * 0.001f * fs_;

    // where the tail starts (input colour) and how much faster highs die than lows
    const float b0 = std::min(0.98f, 0.15f + 0.8f * (c.bright * 0.5f + tone * 0.5f));
    const float fc0 = -std::log(1.0f - b0) * 48000.0f / float(kTau);
    inK_ = clamp(1.0f - std::exp(-float(kTau) * fc0 / fs_), 0.02f, 1.0f);
    const float hfDecay = decay * clamp(0.12f + 0.42f * tone, 0.1f, 0.6f) * c.hf;
    if (type_ == tSpring) {
      float sum = 0;
      for (int i = 0; i < 3; i++) {
        springG_[i] = std::pow(10.0f, -3.0f * springTd_[i] / (decay * fs_));
        sum += 1.0f - springG_[i] * springG_[i];
      }
      lossK_ = clamp(1.0f - std::exp(-float(kTau) * (2200.0f + 2600.0f * tone) / fs_), 0.05f, 1.0f);
      tailGain_ = 0.85f * std::sqrt(sum / 3.0f / 1.36f);
    } else {
      float total = 0;
      for (int i = 0; i < kLines; i++) {
        const float L = float(len_[i]);
        const float gdc = std::pow(10.0f, -3.0f * L / (decay * fs_)), ghf = std::pow(10.0f, -3.0f * L / (hfDecay * fs_));
        const float r = ghf / gdc, a = (1.0f - r) / (1.0f + r);
        g_[i] = gdc; dampK_[i] = 1.0f - a;
        total += L;
      }
      tailGain_ = c.gain * std::sqrt(0.349f * (total / fs_) / decay);
    }
    hp_.set(Bq::Highpass, 140, -3, 0, fs_);
    const float lpf = 2500.0f * std::pow(6.0f, tone);
    lp_[0].set(Bq::Lowpass, lpf, -3, 0, fs_); lp_[1].set(lp_[0].c);
    send_.tick(active_ ? 1.0f : 0.0f, s.ctrl);
    wet_.tick(p[kMix], s.ctrl);
    shimmer_ = type_ == tShimmer ? 0.5f : 0.0f;
  }

  void process(float* L, float* R, int n) override {
    const Cfg& c = kCfg[type_];
    const float modD = c.mod * 0.001f * fs_;
    const float dph0 = float(kTau) * 0.71f / fs_, dph1 = float(kTau) * 1.13f / fs_, dWob = float(kTau) * 0.37f / fs_;
    float pk = 0;
    for (int i = 0; i < n; i++) {
      const float xL = L[i], xR = R[i];
      pre_.write(float(hp_.tick(0.5f * (xL + xR) * send_.step())));
      float x = pre_.linear(double(preN_) + 1.0);
      float wL, wR;
      if (type_ == tSpring) {
        // band-limit to the spring's range, then three springs of different lengths
        inLp_[0] += springK_ * (x - inLp_[0]); inLp_[1] += springK_ * (inLp_[0] - inLp_[1]);
        inLp_[2] += springK_ * (inLp_[1] - inLp_[2]); inLp_[3] += springK_ * (inLp_[2] - inLp_[3]);
        const float in = inLp_[3];
        const float s0 = spring_[0].tick(in, springG_[0], lossK_, dWob);
        const float s1 = spring_[1].tick(in, springG_[1], lossK_, dWob * 1.31f);
        const float s2 = spring_[2].tick(in, springG_[2], lossK_, dWob * 0.83f);
        wL = (s0 + 0.6f * s2) * tailGain_; wR = (s1 - 0.6f * s2) * tailGain_;
        wL = float(spLp_[0].tick(wL)); wR = float(spLp_[1].tick(wR));
      } else {
        // early reflections straight off the pre-delay line
        float eL = 0, eR = 0;
        for (int k = 0; k < c.erN; k += 2) {
          eL += tapG_[k] * pre_.at(int(preN_) + tapN_[k]);
          eR += tapG_[k + 1] * pre_.at(int(preN_) + tapN_[k + 1]);
        }
        erLp_[0] += 0.5f * (eL - erLp_[0]); erLp_[1] += 0.5f * (eR - erLp_[1]);

        if (shimmer_ > 0) x += shimFb_;
        inLp_[0] += inK_ * (x - inLp_[0]); inLp_[1] += inK_ * (inLp_[0] - inLp_[1]);
        float d = inLp_[1];
        for (auto& ap : diff_) d = ap.tick(d);

        modPh_[0] += dph0; if (modPh_[0] > float(kTau)) modPh_[0] -= float(kTau);
        modPh_[1] += dph1; if (modPh_[1] > float(kTau)) modPh_[1] -= float(kTau);
        float v[kLines];
        for (int k = 0; k < kLines; k++) {
          const float o = k == 2 ? line_[k].cubic(double(len_[k]) + modD * std::sin(modPh_[0]))
                        : k == 5 ? line_[k].cubic(double(len_[k]) + modD * std::sin(modPh_[1]))
                        : line_[k].at(len_[k]);
          damp_[k] += dampK_[k] * (o - damp_[k]);
          v[k] = damp_[k] * g_[k];
        }
        const float oL = v[0] - v[2] + v[4] - v[6], oR = v[1] - v[3] + v[5] - v[7];
        // Hadamard mix: every line feeds every other, energy preserved
        for (int h = 1; h < kLines; h <<= 1)
          for (int a = 0; a < kLines; a += h << 1)
            for (int b = a; b < a + h; b++) { const float p = v[b], q = v[b + h]; v[b] = p + q; v[b + h] = p - q; }
        for (int k = 0; k < kLines; k++) line_[k].write(v[k] * 0.35355339f + ((k & 1) ? -d : d));
        wL = oL * tailGain_ + erLp_[0] * erGain_; wR = oR * tailGain_ + erLp_[1] * erGain_;
        if (shimmer_ > 0) {
          const float up = shifter_.tick(0.5f * (wL + wR));
          shimLp_ += 0.45f * (up - shimLp_);
          shimHp_ += 0.04f * (shimLp_ - shimHp_);
          shimFb_ = std::tanh((shimLp_ - shimHp_) * shimmer_);
        }
      }
      const float w = wet_.step() * fade_.step();
      wL = float(lp_[0].tick(wL)); wR = float(lp_[1].tick(wR));
      L[i] = xL + wL * w; R[i] = xR + wR * w;
      pk = std::max(pk, std::max(std::abs(wL), std::abs(wR)));
    }
    quiet_ = pk < 1e-5f ? quiet_ + float(n) : 0;
  }

 private:
  void clearTank() {
    pre_.clear();
    for (auto& l : line_) l.clear();
    for (auto& d : diff_) d.d.clear();
    for (auto& sp : spring_) sp.clear();
    for (float& v : damp_) v = 0;
    for (float& v : inLp_) v = 0;
    erLp_[0] = erLp_[1] = 0; shimFb_ = shimLp_ = shimHp_ = 0;
    modPh_[0] = 0; modPh_[1] = 1.7f;
    hp_.reset(); lp_[0].reset(); lp_[1].reset(); spLp_[0].reset(); spLp_[1].reset();
    shifter_.reset(); shifter_.setRatio(2.0);
  }
  void configure(int type) {
    type_ = type;
    const Cfg& c = kCfg[type];
    for (int i = 0; i < kLines; i++) len_[i] = std::max(8, int(c.lines[i] * 0.001f * fs_ + 0.5f)) | 1;
    for (int i = 0; i < kDiff; i++) { diff_[i].len = std::max(2, int(c.diff[i] * 0.001f * fs_ + 0.5f)); diff_[i].g = c.diffG; }
    // early reflections: a fixed scatter of taps, thinning and fading across the span
    Rng rng(0xE4A11u + uint32_t(type) * 7919u);
    float e = 0;
    for (int k = 0; k < c.erN; k++) {
      const float t = 0.0015f + rng.uni() * c.erSpan;
      tapN_[k] = std::max(1, int(t * fs_));
      tapG_[k] = (rng.uni() < 0.5f ? -1.0f : 1.0f) * (1.0f - t / (c.erSpan * 1.4f)) * (0.4f + 0.6f * rng.uni());
      e += tapG_[k] * tapG_[k];
    }
    erGain_ = c.erN ? c.er * 0.55f / std::sqrt(e) : 0.0f;
    // springs: stretch the all-passes so their dispersion band ends near 4.3 kHz
    const int stretch = clamp(int(fs_ / (2.0f * 4300.0f) + 0.5f), 1, Spring::kMaxStretch);
    const float tdMs[3] = { 33.1f, 37.9f, 41.3f }, coef[3] = { 0.62f, 0.60f, 0.64f };
    for (int i = 0; i < 3; i++) {
      Spring& sp = spring_[i];
      sp.stretch = stretch; sp.a = coef[i];
      springTd_[i] = tdMs[i] * 0.001f * fs_;
      const float chainDc = Spring::kStages * stretch * (1.0f - sp.a) / (1.0f + sp.a);
      sp.loop = std::max(4.0f, springTd_[i] - chainDc);
    }
    const float fcs = fs_ / (2.0f * stretch) * 0.92f;
    springK_ = clamp(1.0f - std::exp(-float(kTau) * fcs * 1.6f / fs_), 0.05f, 1.0f);
    spLp_[0].set(Bq::Lowpass, fcs, -1, 0, fs_); spLp_[1].set(spLp_[0].c);
  }

  float fs_ = 48000;
  int type_ = -1;
  bool active_ = true;
  DelayLine pre_, line_[kLines];
  Allpass diff_[kDiff];
  Spring spring_[3];
  PitchShifter shifter_;
  Biquad hp_, lp_[2], spLp_[2];
  Glide decay_, tone_, preT_;
  Smooth send_, wet_, fade_;
  int len_[kLines] = {}, tapN_[kMaxTaps] = {};
  float tapG_[kMaxTaps] = {}, g_[kLines] = {}, dampK_[kLines] = {}, damp_[kLines] = {};
  float inLp_[4] = {}, erLp_[2] = {}, modPh_[2] = {}, springG_[3] = {}, springTd_[3] = {};
  float inK_ = 1, preN_ = 0, tailGain_ = 1, erGain_ = 0, lossK_ = 0.3f, springK_ = 0.5f;
  float shimmer_ = 0, shimFb_ = 0, shimLp_ = 0, shimHp_ = 0, quiet_ = 1e9f;
};
}  // namespace

GX_MODULE(reverb, Reverb)
