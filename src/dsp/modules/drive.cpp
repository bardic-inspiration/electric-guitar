// 04 DRIVE - seven clipping circuits behind one pedal: pre-emphasis, clipper, tone filter and
// automatic level compensation, so turning up gain adds saturation rather than volume.
// The clipper runs at 2x through polyphase IIR half-bands with antiderivative anti-aliasing.
// meters: none
#include <algorithm>
#include <cmath>
#include <array>
#include "core/biquad.h"
#include "core/halfband.h"
#include "core/shaper.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kMode, kGain, kTone, kLevel };

struct Mode {
  const char* name;
  double (*curve)(double);
  float gain[2];      // dB at gain 0 and 1
  float hp;           // pre-clip high-pass (Hz): how much bass reaches the clipper
  float peq[3];       // pre-clip peak: Hz, dB, Q
  float dry;          // clean signal summed with the clipped one
  float scoop;        // post-clip 1 kHz peak (dB)
  float tone[2];      // low-pass range of the tone knob (Hz)
  float att;          // roughly what the pre-emphasis leaves of a low note, for level matching
  float trim;
  float dc;           // post-clip high-pass (Hz)
};

double softplus(double x) { return x > 6 ? x : std::log1p(std::exp(6.0 * x)) / 6.0; }

const std::array<Mode, 7> kModes = { {
  // OD: mid-focused soft clip summed with the clean signal (screamer style), gentle tone
  { "OD", [](double v) { return std::tanh(v); }, { 0, 40 }, 720, { 1000, 0, 0.7f }, 1, 0, { 700, 6000 }, 0.3f, 1, 20 },
  // CRUNCH: asymmetric tube-like saturation with a bright pre-emphasis
  { "CRUNCH", [](double v) { return std::tanh(v + 0.4) - std::tanh(0.4); }, { 4, 40 }, 110, { 2600, 5, 0.7f }, 0, 0, { 1800, 9000 }, 0.9f, 1, 20 },
  // DIST: hard knee clip, upper-mid focus
  { "DIST", [](double v) { return v / std::pow(1.0 + std::pow(std::abs(v), 2.5), 0.4); }, { 14, 50 }, 90, { 1400, 4, 0.8f }, 0, 0, { 900, 7500 }, 0.9f, 0.75f, 20 },
  // FUZZ: heavy asymmetric saturation, scooped mids
  { "FUZZ", [](double v) { return std::tanh(2 * v + 0.3) - std::tanh(0.3); }, { 20, 56 }, 60, { 600, 3, 0.6f }, 0, -9, { 1500, 9000 }, 1, 0.8f, 20 },
  // RAT: op-amp into hard diode clipping; bass stays cleaner than treble, filter rolls off the top
  { "RAT", [](double v) { return v / std::pow(1.0 + std::pow(std::abs(v), 4.0), 0.25); }, { 8, 54 }, 60, { 1600, 6, 0.5f }, 0, 0, { 500, 8000 }, 0.85f, 0.72f, 20 },
  // GATED: bias-starved fuzz with a dead zone; low gain spits and cuts out, high gain sustains
  { "GATED", [](double v) { return std::tanh(1.5 * softplus(v - 1.2)) - 0.7 * std::tanh(1.2 * softplus(-v - 1.6)); },
    { 24, 52 }, 100, { 800, 4, 0.7f }, 0, 0, { 1200, 8000 }, 1, 0.7f, 30 },
  // OCTA: rectifier fuzz that folds the wave over itself, adding the octave above
  { "OCTA", [](double v) { return std::tanh(1.5 * std::abs(v)) + 0.3 * std::tanh(1.5 * v); }, { 14, 46 }, 300, { 1200, 3, 0.7f }, 0, 0, { 1500, 9000 }, 0.8f, 0.9f, 90 },
} };

constexpr int kMakeupN = 65;
constexpr float kPluck = 0.25f;   // typical guitar peak after the input stage

struct Tables {
  std::array<ShaperTable, kModes.size()> shape;
  std::array<std::array<float, kMakeupN>, kModes.size()> makeup{};
  Tables() {
    // a plucked note: decaying 196 Hz sine. Makeup matches its energy before and after the clipper.
    std::array<float, 4800> sim;
    for (size_t i = 0; i < sim.size(); i++)
      sim[i] = kPluck * float(std::exp(-double(i) / 4800.0 / 0.6) * std::sin(kTau * 196.0 * double(i) / 4800.0));
    for (size_t m = 0; m < kModes.size(); m++) {
      const Mode& md = kModes[m];
      shape[m].build(md.curve, 8.0, 4096, true);
      for (int k = 0; k < kMakeupN; k++) {
        const float g = dbToLin(lerp(md.gain[0], md.gain[1], float(k) / (kMakeupN - 1)));
        double si = 0, so = 0;
        for (float x : sim) {
          const double y = md.dry * x + shape[m].fv(double(g) * md.att * x);
          si += double(x) * x; so += y * y;
        }
        makeup[m][size_t(k)] = md.trim * float(std::sqrt(si / std::max(so, 1e-12)));
      }
    }
  }
  float makeupAt(int m, float gain01) const {
    const float p = clamp(gain01, 0.0f, 1.0f) * (kMakeupN - 1);
    const int i = std::min(int(p), kMakeupN - 2);
    return lerp(makeup[size_t(m)][size_t(i)], makeup[size_t(m)][size_t(i + 1)], p - float(i));
  }
};
const Tables& tables() { static const Tables t; return t; }

class Drive final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "drive"; m.name = "Drive"; m.tag = "DR"; m.order = 40;
      std::vector<std::string> names;
      for (const auto& md : kModes) names.push_back(md.name);
      m.params = {
        pOpt("mode", "Mode", names, 0),
        pLin("gain", "Gain", 0, 1, 0.5f, Unit::Pct),
        pLin("tone", "Tone", 0, 1, 0.5f, Unit::Pct),
        pLin("level", "Level", -18, 12, 0, Unit::dB, 0.5f),
      };
      auto P = [](const char* n, float mode, float g, float t, float lv) {
        return PresetDef{ n, { { "mode", mode }, { "gain", g }, { "tone", t }, { "level", lv } } };
      };
      m.presets = {
        P("Clean Boost", 0, 0, 0.6f, 6),
        P("Edge of Breakup", 1, 0.2f, 0.55f, 0),
        P("Blues Drive", 0, 0.45f, 0.45f, 0),
        P("Crunch", 1, 0.5f, 0.5f, 0),
        P("Classic Rock", 2, 0.45f, 0.5f, 0),
        P("High Gain", 2, 0.85f, 0.45f, -1),
        P("Fuzz", 3, 0.55f, 0.55f, 0),
        P("Doom Fuzz", 3, 0.95f, 0.3f, 0),
        P("Garage Rat", 4, 0.4f, 0.55f, 0),
        P("Shred Box", 2, 0.65f, 0.6f, 0),
        P("Velcro", 5, 0.35f, 0.6f, 0),
        P("Factory Fuzz", 5, 0.75f, 0.5f, 0),
        P("Octave Fuzz", 6, 0.6f, 0.55f, 0),
      };
      return m;
    }();
    return i;
  }

  void prepare(const Shared& s) override {
    fs_ = s.sr;
    tables();
    up_.design(6, 0.1); upDry_.design(6, 0.1); down_.design(6, 0.1);
    for (auto* g : { &hpF_, &peqF_, &peqG_, &peqQ_, &scoopG_, &lpF_, &dcF_ }) g->setTime(0.01, s.tickRate);
    for (auto* g : { &pre_, &dry_, &lvl_, &fade_ }) g->setTime(0.01, s.tickRate);
    fade_.setTime(0.003, s.tickRate);
    reset();
  }
  void reset() override {
    for (auto* g : { &hpF_, &peqF_, &peqG_, &peqQ_, &scoopG_, &lpF_, &dcF_ }) g->reset();
    for (auto* g : { &pre_, &dry_, &lvl_, &fade_ }) g->reset();
    for (auto* b : { &hp_, &peq_, &scoop_, &lp_, &dc_ }) b->reset();
    up_.reset(); upDry_.reset(); down_.reset(); adaa_.reset();
    pd_ = 0; mode_ = -1; fadeTarget_ = 1;
  }
  int latency() const override { return 3; }

  void control(const float* p, Shared& s) override {
    const int want = clamp(int(p[kMode] + 0.5f), 0, int(kModes.size()) - 1);
    if (mode_ < 0) mode_ = want;
    // changing circuit: dip the output, swap the clipper, come back
    if (want != mode_) {
      fadeTarget_ = 0;
      if (fade_.cur < 0.02f) { mode_ = want; adaa_.reset(); }
    } else {
      fadeTarget_ = 1;
    }
    fade_.tick(fadeTarget_, s.ctrl);

    const Mode& m = kModes[size_t(mode_)];
    table_ = &tables().shape[size_t(mode_)];
    const float gain = p[kGain];
    hp_.set(Bq::Highpass, hpF_.next(m.hp), -3, 0, fs_);
    peq_.set(Bq::Peaking, peqF_.next(m.peq[0]), peqQ_.next(m.peq[2]), peqG_.next(m.peq[1]), fs_);
    scoop_.set(Bq::Peaking, 1000, 0.5, scoopG_.next(m.scoop), fs_);
    lp_.set(Bq::Lowpass, lpF_.next(m.tone[0] * std::pow(m.tone[1] / m.tone[0], p[kTone])), -3, 0, fs_);
    dc_.set(Bq::Highpass, dcF_.next(m.dc), -3, 0, fs_);
    pre_.tick(dbToLin(lerp(m.gain[0], m.gain[1], gain)), s.ctrl);
    dry_.tick(m.dry, s.ctrl);
    lvl_.tick(tables().makeupAt(mode_, gain) * dbToLin(p[kLevel]), s.ctrl);
  }

  // clipping curve at the current mode and gain, input -1..1 (a hard-picked note), output normalised
  bool transfer(const float* p, const float* x, float* y, int n) const override {
    const int mode = clamp(int(p[kMode] + 0.5f), 0, int(kModes.size()) - 1);
    const Mode& m = kModes[size_t(mode)];
    const ShaperTable& t = tables().shape[size_t(mode)];
    const double k = double(dbToLin(lerp(m.gain[0], m.gain[1], p[kGain]))) * kPluck * m.att;
    double norm = std::max(std::abs(t.fv(k)), std::abs(t.fv(-k)));
    if (norm < 1e-6) norm = 1;
    for (int i = 0; i < n; i++) y[i] = float(t.fv(k * x[i]) / norm);
    return true;
  }

  void process(float* l, float*, int n) override {
    const ShaperTable& t = *table_;
    for (int i = 0; i < n; i++) {
      const double x = l[i];
      const double v = peq_.tick(hp_.tick(x)) * pre_.step();
      const double g = dry_.step();
      up_.up(v);
      const double u0 = up_.s0, u1 = up_.s1;
      // the clean path gets the same half-sample average ADAA applies in its linear region
      upDry_.up(x);
      const double e0 = upDry_.s0, e1 = upDry_.s1;
      const double y0 = adaa_.tick(t, u0) + g * 0.5 * (e0 + pd_);
      const double y1 = adaa_.tick(t, u1) + g * 0.5 * (e1 + e0);
      pd_ = e1;
      const double y = down_.down(y0, y1);
      l[i] = float(dc_.tick(lp_.tick(scoop_.tick(y))) * lvl_.step() * fade_.step());
    }
  }

 private:
  double fs_ = 48000, pd_ = 0;
  int mode_ = -1;
  float fadeTarget_ = 1;
  const ShaperTable* table_ = nullptr;
  Biquad hp_, peq_, scoop_, lp_, dc_;
  Halfband up_, upDry_, down_;
  Adaa adaa_;
  Glide hpF_, peqF_, peqG_, peqQ_, scoopG_, lpF_, dcF_;
  Smooth pre_, dry_, lvl_, fade_;
};
}  // namespace

GX_MODULE(drive, Drive)
