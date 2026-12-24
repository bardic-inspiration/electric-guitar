// 05 AMP - six amplifiers, each built from the same parts as the real thing:
//   input coupling and bright cap -> triode stages with bass shaping between them -> the passive
//   tone stack of that amp (actual component values) -> presence / resonance -> push-pull power
//   stage whose headroom sags under load -> output transformer.
// The nonlinear part runs at 4x through polyphase IIR half-bands with anti-aliased shapers.
// Level compensation keeps loudness roughly constant across the gain range, so the gain knob
// picks a character, not a volume.
// meters: 0 power-supply sag (0..1)
#include <algorithm>
#include <cmath>
#include <array>
#include "core/biquad.h"
#include "core/halfband.h"
#include "core/shaper.h"
#include "core/smooth.h"
#include "core/tonestack.h"
#include "module.h"

namespace {
using namespace gx;
enum { kModel, kGain, kBass, kMid, kTreble, kPres, kLevel };
enum { cTriodeA, cTriodeB, cSolid, cCurves };

struct Model {
  const char* name;
  float inHp;                  // input coupling (Hz)
  float brightF, brightDb;     // bright cap: treble lift that fades as gain comes up
  float g1[2]; int c1;         // first stage drive (dB at gain 0 and 1) and curve
  float tightF, tightDb;       // bass cut between stages: how tight the low end clips
  float g2[2]; int c2;
  float g3[2]; int c3;         // third stage (lead voicing); 0,0 = absent
  float fizzF;                 // low-pass after the preamp (Hz)
  ToneStackParts ts;
  float presF, presDb;         // presence shelf range
  float resF, resDb;           // low resonance from the speaker's impedance bump
  float pg[2];                 // drive into the power stage (dB)
  float knee, bias;            // power tube knee hardness and push-pull imbalance
  float sag;                   // 0..1 power-supply droop
  float otHp, otLp;            // output transformer bandwidth (Hz)
};

constexpr double pF = 1e-12, nF = 1e-9, k = 1e3, M = 1e6;
const std::array<Model, 6> kModels = { {
  // CLEAN: blackface 2x12. Scooped, glassy, a lot of headroom, tight supply.
  { "CLEAN", 60, 2200, 3, { -6, 14 }, cTriodeA, 150, -2, { 0, 6 }, cTriodeA, { 0, 0 }, cTriodeA, 9000,
    { 250 * k, 250 * k, 10 * k, 100 * k, 250 * pF, 100 * nF, 47 * nF }, 3500, 8, 100, 2, { -6, 14 }, 4.0f, 0.05f, 0.12f, 45, 12000 },
  // TWEED: small 50s combo. Thick mids, loose bass, breaks up early and sags.
  { "TWEED", 40, 2500, 0, { 0, 26 }, cTriodeA, 120, -1, { 2, 14 }, cTriodeA, { 0, 0 }, cTriodeA, 7000,
    { 250 * k, 1 * M, 25 * k, 56 * k, 250 * pF, 20 * nF, 20 * nF }, 3000, 6, 90, 3, { -2, 18 }, 2.5f, 0.10f, 0.5f, 50, 9000 },
  // CHIME: British class A 2x12 with the top-boost channel. No negative feedback: soft, compressive, bright.
  { "CHIME", 80, 2500, 3, { -2, 24 }, cTriodeA, 200, -3, { 0, 12 }, cTriodeA, { 0, 0 }, cTriodeA, 10000,
    { 1 * M, 1 * M, 10 * k, 100 * k, 50 * pF, 22 * nF, 22 * nF }, 4000, 8, 110, 3, { 0, 18 }, 2.0f, 0.08f, 0.4f, 60, 12000 },
  // CRUNCH: British stack. Bass is cut hard before the second stage, which is the whole sound.
  { "CRUNCH", 70, 2000, 4, { 6, 34 }, cTriodeA, 400, -8, { 6, 26 }, cTriodeB, { 0, 0 }, cTriodeA, 8000,
    { 220 * k, 1 * M, 22 * k, 33 * k, 470 * pF, 22 * nF, 22 * nF }, 3500, 9, 100, 3.5f, { 0, 14 }, 3.0f, 0.06f, 0.25f, 55, 10000 },
  // LEAD: modern high gain. Three cascaded stages, very tight, big low resonance, clean power stage.
  { "LEAD", 90, 2500, 3, { 14, 36 }, cTriodeA, 500, -10, { 10, 30 }, cTriodeB, { 6, 20 }, cTriodeB, 6500,
    { 250 * k, 1 * M, 25 * k, 47 * k, 470 * pF, 20 * nF, 20 * nF }, 4000, 8, 85, 5, { -2, 8 }, 3.5f, 0.04f, 0.12f, 50, 9000 },
  // JAZZ: solid-state clean. Flat, fast, never breaks up until it runs out of rail.
  { "JAZZ", 30, 4000, 3, { -8, 10 }, cSolid, 100, 0, { 0, 0 }, cSolid, { 0, 0 }, cTriodeA, 14000,
    { 250 * k, 250 * k, 25 * k, 100 * k, 250 * pF, 47 * nF, 47 * nF }, 5000, 6, 100, 0, { -4, 8 }, 8.0f, 0.0f, 0.0f, 30, 16000 },
} };

// Loudness trim (dB) per model at 13 gain settings, measured through a cabinet with a played
// phrase (tools: `gx calibrate`). Keeps the level steady while gain changes the character.
constexpr int kMakeupN = 13;
const float kMakeupDb[6][kMakeupN] = {
#include "amp_makeup.inc"
};

double knee(double v, double p) { return v / std::pow(1.0 + std::pow(std::abs(v), p), 1.0 / p); }

// Coupling capacitor between stages: removes the offset an asymmetric stage builds up under drive.
struct Coupling {
  double z = 0, k = 0;
  void set(double hz, double fs) { k = 1.0 - std::exp(-kTau * hz / fs); }
  void reset() { z = 0; }
  inline double tick(double x) { const double y = x - z; z += k * y; return y; }
};

// The bass control is an audio-taper pot: most of its resistance arrives in the last third of the
// travel, which is what spreads its effect evenly over the knob.
float bassTaper(float knob) { return knob * knob * knob; }

struct Tables {
  std::array<ShaperTable, cCurves> pre;
  std::array<ShaperTable, kModels.size()> power;
  std::array<double, kModels.size()> tsNorm{};
  Tables() {
    // triode: grid conduction limits the positive swing, cutoff rounds the negative one much later.
    // The stage idles off-centre on that curve, which is where a valve's second harmonic comes from.
    auto biased = [](double (*g)(double), double b) { return [g, b](double v) { return (g(v + b) - g(b)) / ((g(b + 1e-4) - g(b - 1e-4)) / 2e-4); }; };
    pre[cTriodeA].build(biased([](double v) { return v >= 0 ? std::tanh(v) : 1.3 * std::tanh(v / 1.3); }, 0.22), 8.0, 4096, false);
    pre[cTriodeB].build(biased([](double v) { return v >= 0 ? 0.9 * knee(v / 0.9, 3.0) : 1.4 * std::tanh(v / 1.4); }, 0.3), 8.0, 4096, false);
    pre[cSolid].build([](double v) { return knee(v, 8.0); }, 8.0, 4096, false);
    for (size_t i = 0; i < kModels.size(); i++) {
      const Model& m = kModels[i];
      const double p = m.knee, b = m.bias;
      power[i].build([p, b](double v) { return knee(v + b, p) - knee(b, p); }, 8.0, 4096, false);
      // bring the stack's loss back to unity around the guitar's body with the controls at noon
      double sum = 0;
      const double fr[] = { 150, 300, 600, 1200, 2400 };
      for (double f : fr) sum += toneStackAnalogDb(m.ts, 0.5, 0.5, bassTaper(0.5f), f);
      tsNorm[i] = std::pow(10.0, -(sum / 5.0) / 20.0);
    }
  }
};
const Tables& tables() { static const Tables t; return t; }

float makeupDb(int model, float gain) {
  const float p = clamp(gain, 0.0f, 1.0f) * (kMakeupN - 1);
  const int i = std::min(int(p), kMakeupN - 2);
  return lerp(kMakeupDb[model][i], kMakeupDb[model][i + 1], p - float(i));
}

class Amp final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "amp"; m.name = "Amp"; m.tag = "AMP"; m.order = 45; m.wide = 2;
      std::vector<std::string> names;
      for (const auto& md : kModels) names.push_back(md.name);
      m.params = {
        pOpt("model", "Model", names, 0),
        pLin("gain", "Gain", 0, 1, 0.35f, Unit::Pct),
        pLin("bass", "Bass", 0, 1, 0.5f, Unit::Pct),
        pLin("mid", "Mid", 0, 1, 0.5f, Unit::Pct),
        pLin("treble", "Treble", 0, 1, 0.5f, Unit::Pct),
        pLin("pres", "Pres", 0, 1, 0.4f, Unit::Pct),
        pLin("level", "Level", -18, 12, 0, Unit::dB, 0.5f),
      };
      auto P = [](const char* n, float model, float g, float b, float mi, float t, float pr, float lv) {
        return PresetDef{ n, { { "model", model }, { "gain", g }, { "bass", b }, { "mid", mi }, { "treble", t }, { "pres", pr }, { "level", lv } } };
      };
      m.presets = {
        P("Glass Clean", 0, 0.3f, 0.62f, 0.5f, 0.55f, 0.45f, 0),
        P("Clean Pushed", 0, 0.7f, 0.55f, 0.6f, 0.55f, 0.4f, 0),
        P("Tweed Warm", 1, 0.3f, 0.5f, 0.55f, 0.5f, 0.3f, 0),
        P("Tweed Breakup", 1, 0.62f, 0.45f, 0.6f, 0.55f, 0.4f, 0),
        P("Chime", 2, 0.35f, 0.5f, 0.5f, 0.65f, 0.5f, 0),
        P("Chime Pushed", 2, 0.65f, 0.5f, 0.55f, 0.6f, 0.5f, 0),
        P("Plexi Crunch", 3, 0.5f, 0.58f, 0.6f, 0.6f, 0.5f, 0),
        P("Plexi Roar", 3, 0.82f, 0.58f, 0.65f, 0.55f, 0.55f, 0),
        P("Modern Rhythm", 4, 0.55f, 0.68f, 0.4f, 0.6f, 0.5f, 0),
        P("Modern Lead", 4, 0.8f, 0.62f, 0.6f, 0.55f, 0.45f, 0),
        P("Jazz Clean", 5, 0.4f, 0.5f, 0.5f, 0.5f, 0.3f, 0),
      };
      return m;
    }();
    return i;
  }

  void prepare(const Shared& s) override {
    fs_ = s.sr; os_ = fs_ * 4.0;
    tables();
    upA_.design(6, 0.1); dnA_.design(6, 0.1);     // fs <-> 2fs: steep
    upB_.design(4, 0.25); dnB_.design(4, 0.25);   // 2fs <-> 4fs: the band is already empty above fs/2
    for (auto* g : { &inHpF_, &brF_, &brG_, &tiF_, &tiG_, &fzF_, &prF_, &prG_, &reF_, &reG_, &hpF_, &lpF_, &tT_, &tM_, &tL_, &tN_ })
      g->setTime(0.02, s.tickRate);
    for (auto* g : { &g1_, &g2_, &g3_, &pg_, &lvl_, &fade_ }) g->setTime(0.02, s.tickRate);
    fade_.setTime(0.004, s.tickRate);
    sagA_ = tcCoef(0.006, os_); sagR_ = tcCoef(0.14, os_);
    for (auto* c : { &c1_, &c2_, &c3_ }) c->set(18.0, os_);
    reset();
  }
  void reset() override {
    for (auto* g : { &inHpF_, &brF_, &brG_, &tiF_, &tiG_, &fzF_, &prF_, &prG_, &reF_, &reG_, &hpF_, &lpF_, &tT_, &tM_, &tL_, &tN_ }) g->reset();
    for (auto* g : { &g1_, &g2_, &g3_, &pg_, &lvl_, &fade_ }) g->reset();
    for (auto* b : { &inHp_, &bright_, &tight_, &tight2_, &fizz_, &pres_, &res_, &otHp_, &otLp_ }) b->reset();
    ts_.reset();
    upA_.reset(); upB_.reset(); dnA_.reset(); dnB_.reset();
    a1_.reset(); a2_.reset(); a3_.reset(); ap_.reset();
    c1_.reset(); c2_.reset(); c3_.reset();
    sagZ_ = 0; model_ = -1;
  }
  int latency() const override { return 4; }
  // 100: run without loudness compensation (used by `gx calibrate-amp` to measure the table)
  void command(int code, float value) override { if (code == 100) raw_ = value > 0.5f; }

  void control(const float* p, Shared& s) override {
    const int want = clamp(int(p[kModel] + 0.5f), 0, int(kModels.size()) - 1);
    if (model_ < 0) model_ = want;
    float target = 1;
    if (want != model_) {                  // swap amps during a short dip
      target = 0;
      if (fade_.cur < 0.02f) { model_ = want; a1_.reset(); a2_.reset(); a3_.reset(); ap_.reset(); }
    }
    fade_.tick(target, s.ctrl);

    const Model& m = kModels[size_t(model_)];
    const Tables& T = tables();
    const float gain = p[kGain];
    t1_ = &T.pre[size_t(m.c1)]; t2_ = &T.pre[size_t(m.c2)]; t3_ = &T.pre[size_t(m.c3)]; tp_ = &T.power[size_t(model_)];
    third_ = m.g3[1] > 0;
    sag_ = m.sag;

    inHp_.set(Bq::Highpass, inHpF_.next(m.inHp), -3, 0, fs_);
    bright_.set(Bq::Highshelf, brF_.next(m.brightF), 1, brG_.next(m.brightDb * (1.0f - 0.8f * gain)), fs_);
    const float tf = tiF_.next(m.tightF), tg = tiG_.next(m.tightDb);
    tight_.set(Bq::Lowshelf, tf, 1, tg, os_);
    tight2_.set(Bq::Lowshelf, 150, 1, -3, os_);
    fizz_.set(Bq::Lowpass, fzF_.next(m.fizzF), -3, 0, os_);
    ts_.set(m.ts, tT_.next(p[kTreble]), tM_.next(p[kMid]), tL_.next(bassTaper(p[kBass])), os_, double(tN_.next(float(T.tsNorm[size_t(model_)]))));
    pres_.set(Bq::Highshelf, prF_.next(m.presF), 1, prG_.next(m.presDb * (p[kPres] - 0.3f) / 0.7f), os_);
    res_.set(Bq::Peaking, reF_.next(m.resF), 1.2, reG_.next(m.resDb), os_);
    otHp_.set(Bq::Highpass, hpF_.next(m.otHp), -3, 0, fs_);
    otLp_.set(Bq::Lowpass, lpF_.next(m.otLp), -3, 0, fs_);

    g1_.tick(dbToLin(lerp(m.g1[0], m.g1[1], gain)), s.ctrl);
    g2_.tick(dbToLin(lerp(m.g2[0], m.g2[1], gain)), s.ctrl);
    g3_.tick(dbToLin(lerp(m.g3[0], m.g3[1], gain)), s.ctrl);
    pg_.tick(dbToLin(lerp(m.pg[0], m.pg[1], gain)), s.ctrl);
    lvl_.tick(dbToLin((raw_ ? 0.0f : makeupDb(model_, gain)) + p[kLevel]), s.ctrl);
  }

  // tone stack and presence, as the controls stand
  bool response(const float* p, const float* hz, float* db, int n, double fs) const override {
    const int model = clamp(int(p[kModel] + 0.5f), 0, int(kModels.size()) - 1);
    const Model& m = kModels[size_t(model)];
    const double norm = 20.0 * std::log10(tables().tsNorm[size_t(model)]);
    const BiquadCoefs pr = BiquadCoefs::make(Bq::Highshelf, m.presF, 1, m.presDb * (p[kPres] - 0.3f) / 0.7f, fs * 4);
    const BiquadCoefs re = BiquadCoefs::make(Bq::Peaking, m.resF, 1.2, m.resDb, fs * 4);
    for (int i = 0; i < n; i++)
      db[i] = float(toneStackAnalogDb(m.ts, p[kTreble], p[kMid], bassTaper(p[kBass]), hz[i]) + norm + pr.magDb(hz[i], fs * 4) + re.magDb(hz[i], fs * 4));
    return true;
  }

  void process(float* l, float*, int n) override {
    float sagPk = 0;
    for (int i = 0; i < n; i++) {
      const double x = bright_.tick(inHp_.tick(l[i]));
      const double g1 = g1_.step(), g2 = g2_.step(), g3 = g3_.step(), pg = pg_.step();
      double o[4];
      upA_.up(x);
      const double h0 = upA_.s0, h1 = upA_.s1;
      upB_.up(h0); o[0] = upB_.s0; o[1] = upB_.s1;
      upB_.up(h1); o[2] = upB_.s0; o[3] = upB_.s1;
      for (double& v : o) {
        double s = c1_.tick(-a1_.tick(*t1_, g1 * v));
        s = tight_.tick(s);
        s = c2_.tick(-a2_.tick(*t2_, g2 * s));
        if (third_) s = c3_.tick(-a3_.tick(*t3_, g3 * tight2_.tick(s)));
        s = fizz_.tick(s);
        s = ts_.tick(s);
        s = pres_.tick(res_.tick(s));
        // power stage: the supply droops under sustained load, lowering the ceiling, then recovers
        const double rail = 1.0 - sag_ * sagZ_;
        const double y = rail * ap_.tick(*tp_, pg * s / rail);
        const double e = std::min(1.0, std::abs(y));
        sagZ_ += (e - sagZ_) * (e > sagZ_ ? sagA_ : sagR_);
        v = y;
      }
      const double d0 = dnB_.down(o[0], o[1]), d1 = dnB_.down(o[2], o[3]);
      const double y = dnA_.down(d0, d1);
      l[i] = float(otLp_.tick(otHp_.tick(y)) * lvl_.step() * fade_.step());
      if (sagZ_ > sagPk) sagPk = float(sagZ_);
    }
    meter[0].store(sagPk * sag_, std::memory_order_relaxed);
  }

 private:
  double fs_ = 48000, os_ = 192000;
  int model_ = -1;
  bool third_ = false, raw_ = false;
  float sag_ = 0;
  double sagZ_ = 0, sagA_ = 0, sagR_ = 0;
  const ShaperTable *t1_ = nullptr, *t2_ = nullptr, *t3_ = nullptr, *tp_ = nullptr;
  Biquad inHp_, bright_, tight_, tight2_, fizz_, pres_, res_, otHp_, otLp_;
  ToneStack ts_;
  Halfband upA_, upB_, dnA_, dnB_;
  Adaa a1_, a2_, a3_, ap_;
  Coupling c1_, c2_, c3_;
  Glide inHpF_, brF_, brG_, tiF_, tiG_, fzF_, prF_, prG_, reF_, reG_, hpF_, lpF_, tT_, tM_, tL_, tN_;
  Smooth g1_, g2_, g3_, pg_, lvl_, fade_;
};
}  // namespace

GX_MODULE(amp, Amp)
