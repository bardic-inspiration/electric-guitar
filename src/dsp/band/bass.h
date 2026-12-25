// The bass player. A plucked string as a waveguide: a delay line one period long whose loop loses
// a little level and more treble on every pass, plucked at one place and picked up at another, in
// two polarisations that decay at different rates. Slides move the length of the line, hammer-ons
// change it without a pluck, a lifted finger raises the loss. Then an amplifier: a warm stage that
// bends, a speaker's roll-off, and levelling. The synth voice is two saws and a square through a
// four-pole filter, into the same amplifier.
//
// Tones were set against the octave spectra of the reference recordings' bass stems (docs/band.md).
#pragma once
#include <array>
#include "../core/biquad.h"
#include "../core/delayline.h"
#include "../core/math.h"
#include "../core/rng.h"
#include "../core/shaper.h"
#include "patterns.h"

namespace gx::band {

struct BassSpec {
  float width = 3.5f;          // ms the finger or pick takes to leave the string: longer is darker
  float at = 0.2f, pickup = 0.13f;   // pluck and pickup position, fraction of the string from the bridge
  float ring = 5, treble = 1500;     // s of sustain (T60 of the fundamental) and Hz where the loop starts losing highs
  float noise = 0.1f;          // finger or pick noise
  float body = 150, gain = 1;  // Hz above which the string falls away at 6 dB per octave, and the level that costs
  float lowpass = 900;         // the tone knob, Hz
  float drive = 4;             // dB into the amplifier
  float mid = 0, midHz = 700;  // dB
  float speaker = 3500;        // Hz
  float grit = 0;              // 0 .. 1 how much of a fuzz is mixed in
};
const BassSpec& bassSpec(int tone);

class BassVoice {
 public:
  void prepare(double fs) {
    fs_ = fs;
    warm();                                                // built here, not at the first note
    for (String& s : str_) { s.a.resize(int(fs / 38)); s.b.resize(int(fs / 38)); }
    hp_.set(Bq::Highpass, 32, -3, 0, fs);
    attack_ = tcCoef(0.004, fs); release_ = tcCoef(0.16, fs);
    const int tone = tone_ < 0 ? int(Finger) : tone_;
    tone_ = -1;                                            // the filters depend on the rate
    setTone(tone);
    reset();
  }
  void reset() {
    for (String& s : str_) s.clear();
    synth_ = SynthVoice{};
    lp_.reset(); mid_.reset(); hp_.reset(); spk_.reset(); fuzz_.reset(); pre_.reset();
    amp_.reset(); dirt_.reset(); env_ = body_ = 0; cur_ = 0; idle_ = true; quiet_ = 0;
  }
  void setTone(int tone) {
    if (tone == tone_) return;
    tone_ = tone; spec_ = bassSpec(tone);
    bodyK_ = tcCoef(1 / (kTau * spec_.body), fs_);
    lp_.set(Bq::Lowpass, spec_.lowpass, 0, 0, fs_);
    mid_.set(Bq::Peaking, spec_.midHz, 0.8, spec_.mid, fs_);
    spk_.set(Bq::Lowpass, spec_.speaker, -2, 0, fs_);
    pre_.set(Bq::Highpass, 140, -3, 0, fs_);
    fuzz_.set(Bq::Lowpass, 1500, -1, 0, fs_);
    drive_ = dbToLin(spec_.drive);
  }

  // join: 0 pluck, '~' slide from the note that is sounding, '^' hammer-on. dead: a damped string.
  void play(int midi, float vel, char join, bool dead, uint32_t seed) {
    const double hz = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
    idle_ = false; quiet_ = 0;
    if (tone_ == Synth) { synth_.play(hz, dead ? vel * 0.3f : vel, join != 0, dead, fs_); return; }
    String& now = str_[size_t(cur_)];
    if (join && now.ringing) {
      now.tune(hz, spec_, fs_);
      now.glide = tcCoef(join == '~' ? 0.028 : 0.003, fs_);
      now.hold(hz, spec_, fs_, false);
      now.pluck(hz, vel * (join == '~' ? 0.12f : 0.3f), spec_, fs_, seed, true);
      return;
    }
    now.release(0.03, fs_);                                // the finger lands on the string before it plucks
    cur_ ^= 1;
    String& s = str_[size_t(cur_)];
    s.clear();
    s.tune(hz, spec_, fs_);
    s.jump();
    s.hold(hz, spec_, fs_, dead);
    s.pluck(hz, vel, spec_, fs_, seed, false);
  }
  void stop() {
    str_[size_t(cur_)].release(0.09, fs_);
    synth_.gate = false;
  }
  bool idle() const { return idle_; }

  void render(float* out, int n, float gain) {
    for (int i = 0; i < n && !idle_; i++) {
      double x = tone_ == Synth ? double(synth_.next(fs_)) : double(str_[0].next()) + double(str_[1].next());
      body_ += bodyK_ * (float(x) - body_);
      x = lp_.tick(double(body_ * spec_.gain));
      // level the notes before the amp, as a player's hand and a compressor do
      const float a = std::abs(float(x));
      env_ += (a - env_) * (a > env_ ? attack_ : release_);
      const float over = env_ / 0.16f;
      if (over > 1) x *= double(std::pow(over, -0.62f));
      x = mid_.tick(x);
      double y = amp_.tick(warm(), x * double(drive_) * 2.6) / (2.6 * double(drive_));
      if (spec_.grit > 0) {
        const double f = fuzz_.tick(dirt_.tick(warm(), pre_.tick(x) * 70.0));
        y += f * 0.055 * double(spec_.grit);
      }
      y = spk_.tick(hp_.tick(y));
      const float o = float(y) * gain;
      out[i] += o;
      if (std::abs(y) > 3e-6) quiet_ = 0;
      else if (++quiet_ > int(fs_ * 0.05)) reset();        // rung out: costs nothing until the next note
    }
  }

 private:
  static const ShaperTable& warm() {                       // a little asymmetric, so it adds even harmonics too
    static const ShaperTable t([](double x) { return std::tanh(x + 0.18) - std::tanh(0.18); }, 12.0, 4096, false);
    return t;
  }

  struct String {
    DelayLine a, b;                                        // the two polarisations
    double len = 100, want = 100, delay = 0;
    float glide = 1, lpa = 0, lpb = 0, k = 0.2f, ga = 0, gb = 0, gaT = 0, gbT = 0, ease = 0.01f, pick = 0;
    int t = 0, end = 0, w = 1, back = 0, left = 0;         // left: samples until a released string has died away
    float amp = 0, hiss = 0, hissK = 0, nz = 0;
    bool ringing = false;
    Rng rng{ 1 };

    void clear() { a.clear(); b.clear(); lpa = lpb = 0; ringing = false; end = t = left = 0; hiss = 0; ga = gb = gaT = gbT = 0; }
    void tune(double hz, const BassSpec& s, double fs) {
      k = tcCoef(1.0 / (kTau * s.treble), fs);
      const double w0 = kTau * hz / fs, q = 1 - double(k);
      delay = std::atan2(q * std::sin(w0), 1 - q * std::cos(w0)) / w0;      // of the loop's lowpass, at the fundamental
      want = fs / hz - delay;
      pick = s.pickup;
    }
    void jump() { len = want; glide = 1; }
    void hold(double hz, const BassSpec& s, double fs, bool dead) {
      const double ring = dead ? 0.05 : double(s.ring);
      gaT = float(std::pow(10.0, -3.0 / (ring * hz)));
      gbT = float(std::pow(10.0, -3.0 / (0.35 * ring * hz)));
      ease = tcCoef(0.002, fs);
      if (!ringing) { ga = gaT; gb = gbT; }
      if (dead) k = std::min(k, tcCoef(1.0 / (kTau * 350), fs));
      ringing = true; left = 1 << 30;
    }
    void release(double t60, double fs) {
      if (!ringing) return;
      const double period = (want + delay) / fs;
      gaT = gbT = float(std::pow(10.0, -3.0 * period / t60));
      ease = tcCoef(0.004, fs);
      ringing = false; left = int((1.6 * t60 + 0.03) * fs);
    }
    void pluck(double hz, float vel, const BassSpec& s, double fs, uint32_t seed, bool gentle) {
      const double period = fs / hz;
      const float v = clamp(vel, 0.0f, 1.0f);
      rng = Rng(seed);
      w = std::max(3, int(double(s.width) * (1.35 - 0.45 * double(v)) * 0.001 * fs));
      back = std::max(1, int(period * double(s.at) * (1 + 0.06 * double(rng.bi()))));
      end = back + w; t = 0;
      // a short period collects fewer samples of the same pulse: keep the strings equally loud
      amp = std::pow(v, 1.1f) * float(std::sqrt(period / 480.0) * 48.0 / w) * 1.1f * (1 + 0.05f * rng.bi());
      hiss = gentle ? 0 : s.noise * v * v; hissK = std::exp(-1.0f / float(0.006 * fs)); nz = 0;
    }
    inline float next() {
      if (left <= 0) return 0;
      left--;
      float x = 0;
      if (t < end) {
        if (t < w) x += pulse(t);
        if (t >= back) x -= 0.92f * pulse(t - back);
        x *= amp;
        t++;
      }
      if (hiss > 1e-5f) { nz += 0.35f * (rng.bi() - nz); x += nz * hiss * 0.2f; hiss *= hissK; }
      len += (want - len) * double(glide);
      ga += (gaT - ga) * ease; gb += (gbT - gb) * ease;
      lpa += k * (a.cubic(len) - lpa);
      lpb += k * (b.cubic(len * 1.0008) - lpb);
      const float ya = lpa * ga + x, yb = lpb * gb + 0.6f * x;
      a.write(ya); b.write(yb);
      const double tap = double(pick) * len + 1;
      return ya - 0.85f * a.linear(tap) + 0.6f * (yb - 0.85f * b.linear(tap));
    }
    float pulse(int i) const { return 0.5f - 0.5f * float(std::cos(kTau * (i + 0.5) / w)); }
  };

  struct SynthVoice {
    double inc = 0, incT = 0, p1 = 0, p2 = 0.37, p3 = 0;
    float amp = 0, level = 0, filt = 0, vel = 0, glide = 1, s[4] = {}, g = 0.1f;
    int tick = 0;
    bool gate = false, dead = false;
    void play(double hz, float v, bool join, bool muted, double fs) {
      incT = hz / fs; glide = tcCoef(0.02, fs);
      if (!join || amp < 1e-3f) inc = incT;
      vel = v; level = std::pow(v, 0.9f); filt = join ? 0.5f : 1; gate = !muted; dead = muted; tick = 0;
      if (muted) amp = level;
    }
    static double blep(double p, double d) {
      if (p < d) { p /= d; return p + p - p * p - 1; }
      if (p > 1 - d) { p = (p - 1) / d; return p * p + p + p + 1; }
      return 0;
    }
    float next(double fs) {
      if (!gate && amp < 1e-6f) return 0;
      if (tick++ % 16 == 0) {
        const double hz = inc * fs, fc = std::min(9000.0, hz * 1.6 + 120 + double(filt * filt) * (500 + 1900 * double(vel)));
        g = 1 - float(std::exp(-kTau * fc / fs));
        filt *= std::exp(-16.0f / float(0.16 * fs));
      }
      inc += (incT - inc) * double(glide);
      amp += ((gate ? level * (0.72f + 0.28f * filt) : 0.0f) - amp) * (gate ? 1.0f / float(0.003 * fs) : 1.0f / float(0.018 * fs));
      const double d1 = inc * 1.0022, d2 = inc * 0.9978;
      p1 += d1; p1 -= std::floor(p1); p2 += d2; p2 -= std::floor(p2); p3 += inc; p3 -= std::floor(p3);
      double x = (2 * p1 - 1) - blep(p1, d1) + (2 * p2 - 1) - blep(p2, d2);
      const double h = p3 < 0.5 ? p3 + 0.5 : p3 - 0.5;
      x += 0.8 * ((p3 < 0.5 ? 1.0 : -1.0) + blep(p3, inc) - blep(h, inc));
      const float in = float(x) * 0.16f * amp - 0.55f * s[3];             // a touch of resonance
      s[0] += g * (std::tanh(in * 1.5f) / 1.5f * 1.55f - s[0]); s[1] += g * (s[0] - s[1]); s[2] += g * (s[1] - s[2]); s[3] += g * (s[2] - s[3]);
      return s[3];
    }
  };

  double fs_ = 48000;
  BassSpec spec_;
  std::array<String, 2> str_;
  SynthVoice synth_;
  Biquad lp_, mid_, hp_, spk_, fuzz_, pre_;
  Adaa amp_, dirt_;
  float drive_ = 1, body_ = 0, bodyK_ = 1, env_ = 0, attack_ = 0.01f, release_ = 0.001f;
  int tone_ = -1, cur_ = 0, quiet_ = 0;
  bool idle_ = true;
};

inline const BassSpec& bassSpec(int tone) {
  static const std::array<BassSpec, kTones> all = [] {
    std::array<BassSpec, kTones> t;
    t[Flats]  = { 4.6f, 0.24f, 0.16f, 6.0f,  900, 0.05f, 1500, 1.0f, 750, 3, 0, 600, 2600, 0 };      // thumb, old flatwounds, tone rolled off
    t[Finger] = { 3.0f, 0.19f, 0.13f, 10.0f, 1700, 0.12f, 160, 1.7f, 2200, 5, 1, 600, 3200, 0 };
    t[Pick]   = { 1.4f, 0.17f, 0.14f, 10.0f, 2600, 0.45f, 85, 3.2f, 3600, 5, 2, 900, 4200, 0 };
    t[Synth]  = { 3.0f, 0.20f, 0.13f, 5.0f, 1700, 0.00f, 9000, 1.0f, 6000, 5, 0, 600, 4500, 0 };
    t[Fuzz]   = { 1.5f, 0.17f, 0.14f, 12.0f, 2600, 0.35f, 95, 3.0f, 3200, 7, 1, 700, 3800, 1 };
    return t;
  }();
  return all[size_t(clamp(tone, 0, int(kTones) - 1))];
}

}  // namespace gx::band
