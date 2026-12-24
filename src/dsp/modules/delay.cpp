// 08 DELAY - digital / tape / ping-pong / three-head echo. Tempo sync, a saturating feedback loop
// that can sit near self-oscillation without running away, and trails: bypass closes the send, so
// the echoes ring out. Changing the time glides like tape (the pitch bends) instead of clicking.
// meters: 0 current delay time (s)
#include <algorithm>
#include <cmath>
#include "core/biquad.h"
#include "core/delayline.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kMode, kTime, kSync, kFdbk, kTone, kMix };
enum { mDigital, mTape, mPing, mMulti };
constexpr float kMaxTime = 2.5f;
const float kBeats[] = { 0, 1, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f, 1.5f, 2 };

float timeOf(const float* v, float secondsPerBeat) {
  const int sync = clamp(int(v[kSync] + 0.5f), 0, 7);
  return std::min(kMaxTime, sync ? kBeats[sync] * secondsPerBeat : v[kTime] / 1000.0f);
}
inline float sat(float x) { return std::tanh(1.5f * clamp(x, -1.0f, 1.0f)) / 1.5f; }

class Delay final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "delay"; m.name = "Delay"; m.tag = "DL"; m.order = 80; m.stereo = true; m.tails = true;
      m.params = {
        pOpt("mode", "Mode", { "DIGITAL", "TAPE", "PING", "MULTI" }, 0),
        pLog("time", "Time", 20, 2000, 380, Unit::Ms).d([](const float* v) { return v[kSync] > 0.5f; }),
        pOpt("sync", "Sync", { "OFF", "1/4", "1/8.", "1/8", "1/8T", "1/16", "1/4.", "1/2" }, 0),
        pLin("fdbk", "Fdbk", 0, 0.98f, 0.35f, Unit::Pct),
        pLin("tone", "Tone", 0, 1, 0.6f, Unit::Pct),
        pLin("mix", "Mix", 0, 1, 0.3f, Unit::Pct),
      };
      auto P = [](const char* n, float mode, float time, float sync, float fb, float tone, float mix) {
        return PresetDef{ n, { { "mode", mode }, { "time", time }, { "sync", sync }, { "fdbk", fb }, { "tone", tone }, { "mix", mix } } };
      };
      m.presets = {
        P("Slapback", 0, 110, 0, 0.05f, 0.7f, 0.35f),
        P("Quarter", 0, 380, 1, 0.35f, 0.6f, 0.28f),
        P("Dotted Eighth", 0, 380, 2, 0.4f, 0.55f, 0.3f),
        P("Tape Echo", 1, 330, 0, 0.45f, 0.4f, 0.35f),
        P("Rockabilly", 1, 140, 0, 0.15f, 0.5f, 0.4f),
        P("Ping-Pong", 2, 380, 3, 0.5f, 0.55f, 0.35f),
        P("Ambient Wash", 1, 620, 0, 0.72f, 0.3f, 0.42f),
        P("Three Heads", 3, 450, 0, 0.4f, 0.45f, 0.35f),
        P("Lead Echo", 0, 420, 0, 0.3f, 0.5f, 0.22f),
        P("Doubler", 0, 32, 0, 0, 0.8f, 0.4f),
        P("Dub", 1, 500, 0, 0.8f, 0.25f, 0.4f),
      };
      return m;
    }();
    return i;
  }

  void prepare(const Shared& s) override {
    fs_ = float(s.sr);
    for (auto& d : dl_) d.resize(int((kMaxTime + 0.15f) * fs_));
    for (auto* g : { &lpF_, &wowA_, &flutA_ }) g->setTime(0.02, s.tickRate);
    wowA_.setTime(0.05, s.tickRate); flutA_.setTime(0.05, s.tickRate);
    for (auto* g : { &send_, &self_, &cross_, &in1_, &wet_, &multi_ }) g->setTime(0.02, s.tickRate);
    send_.setTime(0.01, s.tickRate);
    kTime_ = tcCoef(0.06, s.sr);
    reset();
  }
  void reset() override {
    for (auto& d : dl_) d.clear();
    for (auto* g : { &lpF_, &wowA_, &flutA_ }) g->reset();
    for (auto* g : { &send_, &self_, &cross_, &in1_, &wet_, &multi_ }) g->reset();
    for (auto* b : { &hp_, &lp_[0], &lp_[1], &lp_[2] }) b->reset();
    tCur_ = -1; wowPh_ = flutPh_ = 0; quiet_ = 1e9f;
  }
  void setActive(bool on) override { active_ = on; if (on) quiet_ = 0; }
  bool silent() const override { return !active_ && quiet_ > (tTarget_ + 0.25f) * fs_; }

  void control(const float* p, Shared& s) override {
    const int mode = clamp(int(p[kMode] + 0.5f), 0, 3);
    const bool ping = mode == mPing, tape = mode == mTape || mode == mMulti, multi = mode == mMulti;
    tTarget_ = timeOf(p, float(s.transport.secondsPerBeat()));
    if (tCur_ < 0) tCur_ = tTarget_;
    const float fb = p[kFdbk], tone = p[kTone];
    const float f = lpF_.next(tape ? 1200.0f * std::pow(5.0f, tone) : 2000.0f * std::pow(8.0f, tone));
    for (auto& b : lp_) b.set(Bq::Lowpass, f, -3, 0, fs_);
    hp_.set(Bq::Highpass, 90, -3, 0, fs_);
    wow_ = wowA_.next(tape ? 0.0012f : 0); flut_ = flutA_.next(tape ? 0.00015f : 0);
    send_.tick(active_ ? 1.0f : 0.0f, s.ctrl);
    self_.tick(ping ? 0 : fb, s.ctrl);
    cross_.tick(ping ? fb : 0, s.ctrl);
    in1_.tick(ping || multi ? 0.0f : 1.0f, s.ctrl);
    multi_.tick(multi ? 1.0f : 0.0f, s.ctrl);
    wet_.tick(p[kMix] * (ping ? 1.1f : 1.0f), s.ctrl);
    meter[0].store(tCur_, std::memory_order_relaxed);
  }

  void process(float* L, float* R, int n) override {
    const float fs = fs_;
    const float dWow = float(kTau) * 0.55f / fs, dFlut = float(kTau) * 6.3f / fs;
    float pk = 0;
    for (int i = 0; i < n; i++) {
      tCur_ += (tTarget_ - tCur_) * kTime_;
      wowPh_ += dWow; if (wowPh_ > float(kTau)) wowPh_ -= float(kTau);
      flutPh_ += dFlut; if (flutPh_ > float(kTau)) flutPh_ -= float(kTau);
      const float t = std::max(0.002f, tCur_ + wow_ * std::sin(wowPh_) + flut_ * std::sin(flutPh_)), d = t * fs;
      const float xL = L[i], xR = R[i];
      const float in = float(hp_.tick(0.5f * (xL + xR) * send_.step()));
      const float f0 = sat(float(lp_[0].tick(dl_[0].cubic(d)))), f1 = sat(float(lp_[1].tick(dl_[1].cubic(d))));
      const float self = self_.step(), cross = cross_.step(), mh = multi_.step();
      dl_[0].write(in + self * f0 + cross * f1);
      dl_[1].write(in * in1_.step() + self * f1 + cross * f0);
      float wL = f0, wR = f1;
      if (mh > 1e-4f) {     // three playback heads on one loop: a third and two thirds of the way round, then the full turn
        const float h1 = dl_[0].cubic(d / 3.0f), h2 = float(lp_[2].tick(dl_[0].cubic(d * 2.0f / 3.0f)));
        wL = f0 + mh * (0.8f * h1 - 0.3f * f0);
        wR = f1 * (1 - mh) + mh * (0.8f * h2 + 0.7f * f0);
      }
      const float w = wet_.step();
      L[i] = xL + w * wL; R[i] = xR + w * wR;
      pk = std::max(pk, std::max(std::abs(wL), std::abs(wR)));
    }
    quiet_ = pk < 1e-5f ? quiet_ + float(n) : 0;
  }

 private:
  float fs_ = 48000, kTime_ = 0;
  DelayLine dl_[2];
  Biquad hp_, lp_[3];
  Glide lpF_, wowA_, flutA_;
  Smooth send_, self_, cross_, in1_, wet_, multi_;
  float tTarget_ = 0.38f, tCur_ = -1, wow_ = 0, flut_ = 0, wowPh_ = 0, flutPh_ = 0, quiet_ = 1e9f;
  bool active_ = true;
};
}  // namespace

GX_MODULE(delay, Delay)
