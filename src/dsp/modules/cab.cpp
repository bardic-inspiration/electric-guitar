// 06 CAB - speaker cabinet and microphone: cone resonance, box notch, presence peak, breakup
// detail and a steep roll-off above the speaker's range. Going direct, this is what turns raw
// clipping into an amp in a room. The last two models are bodies rather than cabinets: a
// resonator cone and an acoustic guitar top.
#include <algorithm>
#include <cmath>
#include <complex>
#include <array>
#include "core/biquad.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kModel, kMic, kLowcut, kHighcut, kMix };

struct Band { float f, g, q; };
struct Model {
  const char* name;
  Band res, box, pres;
  float q;                      // resonance of the roll-off (dB)
  std::array<Band, 3> detail;   // cone breakup / body modes
};
const std::array<Model, 8> kModels = { {
  { "1X12", { 120, 3, 1.2f }, { 650, -3, 1.0f }, { 2600, 4, 1.4f }, 1.5f, { { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } } } },   // open-back combo
  { "2X12", { 105, 4, 1.4f }, { 520, -4, 1.1f }, { 2200, 4, 1.2f }, 2.0f, { { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } } } },
  { "4X12", { 92, 6, 1.6f },  { 420, -5, 1.2f }, { 1900, 5, 1.1f }, 3.0f, { { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } } } },   // closed-back
  { "VINT", { 130, 2, 1.0f }, { 800, -2, 0.9f }, { 3000, 3, 1.5f }, 1.0f, { { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 } } } },   // vintage alnico
  { "BLUE", { 115, 3, 1.3f }, { 480, -2.5f, 1.0f }, { 2900, 5.5f, 1.3f }, 2.5f, { { { 800, -1.5f, 2 }, { 1500, 2, 2.5f }, { 4200, 2.5f, 3 } } } },  // 2x12 alnico, open back: chime
  { "V30",  { 100, 5, 1.5f }, { 380, -5, 1.1f }, { 2500, 6, 1.6f }, 3.5f, { { { 1300, 2.5f, 2 }, { 3600, 2, 4 }, { 6200, -4, 3 } } } },             // modern 4x12: upper-mid bark
  { "RESO", { 220, 4, 2.0f }, { 450, -3, 1.5f }, { 1750, 8, 2.2f }, 2.0f, { { { 900, 5, 3 }, { 2800, 5, 4 }, { 3900, 3, 5 } } } },                  // resonator cone: nasal, metallic
  { "ACOU", { 105, 5, 1.8f }, { 250, 3, 1.5f },  { 5000, 5, 0.8f }, 0.5f, { { { 700, -5, 1.2f }, { 1400, -4, 1.2f }, { 8500, 4, 1 } } } },          // acoustic top: air and sparkle
} };
constexpr int kBands = 10;

// mic: 0 = off-axis at the cone edge (dark) ... 1 = on-axis at the centre (bright)
void bands(const float* v, int model, double fs, BiquadCoefs* out) {
  const Model& m = kModels[size_t(clamp(model, 0, int(kModels.size()) - 1))];
  const float mic = v[kMic], hc = v[kHighcut] * (0.8f + 0.4f * mic);
  out[0] = BiquadCoefs::make(Bq::Highpass, v[kLowcut], -3, 0, fs);
  out[1] = BiquadCoefs::make(Bq::Peaking, m.res.f, m.res.q, m.res.g, fs);
  out[2] = BiquadCoefs::make(Bq::Peaking, m.box.f, m.box.q, m.box.g, fs);
  out[3] = BiquadCoefs::make(Bq::Peaking, m.pres.f * (0.85f + 0.3f * mic), m.pres.q, m.pres.g - 3 + 6 * mic, fs);
  out[4] = BiquadCoefs::make(Bq::Lowpass, hc, m.q, 0, fs);
  out[5] = BiquadCoefs::make(Bq::Lowpass, hc * 1.15f, -6, 0, fs);
  out[6] = BiquadCoefs::make(Bq::Peaking, std::min(hc * 1.7f, 16000.0f), 2, -10, fs);
  for (int i = 0; i < 3; i++) {
    const Band& d = m.detail[size_t(i)];
    out[7 + i] = d.f > 0 ? BiquadCoefs::make(Bq::Peaking, d.f, d.q, d.g, fs) : BiquadCoefs{};
  }
}

class Cab final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "cab"; m.name = "Cab"; m.tag = "CB"; m.order = 60; m.defaultOn = true;
      std::vector<std::string> names;
      for (const auto& md : kModels) names.push_back(md.name);
      m.params = {
        pOpt("model", "Model", names, 0),
        pLin("mic", "Mic", 0, 1, 0.5f).f([](float v, const float*) {
          return v < 0.2f ? std::string("EDGE") : v > 0.8f ? std::string("CTR") : std::to_string(int(std::lround(v * 100))) + "%";
        }),
        pLog("lowcut", "Lo Cut", 30, 300, 75, Unit::Hz),
        pLog("highcut", "Hi Cut", 2000, 12000, 5500, Unit::Hz),
        pLin("mix", "Mix", 0, 1, 1, Unit::Pct),
      };
      auto P = [](const char* n, float model, float mic, float lo, float hi, float mix) {
        return PresetDef{ n, { { "model", model }, { "mic", mic }, { "lowcut", lo }, { "highcut", hi }, { "mix", mix } } };
      };
      m.presets = {
        P("Combo 1x12", 0, 0.55f, 75, 5800, 1),
        P("Open 2x12", 1, 0.5f, 70, 5500, 1),
        P("Closed 4x12", 2, 0.45f, 65, 5000, 1),
        P("Vintage", 3, 0.35f, 90, 4500, 1),
        P("Bright Clean", 0, 0.85f, 85, 8000, 0.85f),
        P("Dark Jazz", 1, 0.1f, 60, 3200, 1),
        P("Blue 2x12", 4, 0.6f, 80, 6500, 1),
        P("Modern 4x12", 5, 0.5f, 70, 5600, 1),
        P("Resonator", 6, 0.6f, 110, 6500, 1),
        P("Acoustic", 7, 0.7f, 70, 11000, 1),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    for (auto* g : { &mic_, &lo_, &hi_ }) g->setTime(0.02, s.tickRate);
    wet_.setTime(0.02, s.tickRate); fade_.setTime(0.004, s.tickRate);
    reset();
  }
  void reset() override {
    for (auto* g : { &mic_, &lo_, &hi_ }) g->reset();
    wet_.reset(); fade_.reset();
    for (auto& b : b_) b.reset();
    model_ = -1;
  }
  void control(const float* p, Shared& s) override {
    const int want = clamp(int(p[kModel] + 0.5f), 0, int(kModels.size()) - 1);
    if (model_ < 0) model_ = want;
    float target = 1;
    if (want != model_) {              // swap the speaker during a short dip instead of jumping
      target = 0;
      if (fade_.cur < 0.02f) model_ = want;
    }
    fade_.tick(target, s.ctrl);
    float v[5] = { float(model_), mic_.next(p[kMic]), lo_.next(p[kLowcut]), hi_.next(p[kHighcut]), p[kMix] };
    BiquadCoefs c[kBands];
    bands(v, model_, fs_, c);
    for (int i = 0; i < kBands; i++) b_[i].set(c[i]);
    wet_.tick(p[kMix], s.ctrl);
  }
  bool response(const float* p, const float* hz, float* db, int n, double fs) const override {
    BiquadCoefs c[kBands];
    bands(p, int(p[kModel] + 0.5f), fs, c);
    const double mix = p[kMix];
    for (int i = 0; i < n; i++) {
      std::complex<double> h = 1;
      for (const auto& k : c) h *= k.at(hz[i], fs);
      db[i] = float(20.0 * std::log10(std::max(1e-9, std::abs(h * mix + (1.0 - mix)))));   // wet and dry sum as vectors
    }
    return true;
  }
  void process(float* l, float*, int n) override {
    for (int i = 0; i < n; i++) {
      const double x = l[i];
      double y = x;
      for (auto& b : b_) y = b.tick(y);
      const float w = wet_.step();
      l[i] = float(y * w * fade_.step() + x * (1.0f - w));
    }
  }

 private:
  double fs_ = 48000;
  int model_ = -1;
  Biquad b_[kBands];
  Glide mic_, lo_, hi_;
  Smooth wet_, fade_;
};
}  // namespace

GX_MODULE(cab, Cab)
