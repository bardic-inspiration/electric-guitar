// The drum synthesiser. A hit is a few swept, decaying sines (the shell and the head) plus noise
// in octave bands, each band with its own level and decay: enough to describe a snare's wires or a
// cymbal's wash, and in the same terms the reference recordings were measured in (docs/band.md).
// Cymbals use a second kind of noise made of several hundred fixed partials, because that is what
// a plate of bronze is; white noise only sounds like a hiss. No samples.
//
// Every value of a hit is computed when it is struck; per-sample work is table reads and
// multiplications, so a voice costs next to nothing and renders the same at any block size.
#pragma once
#include <array>
#include <memory>
#include <vector>
#include "../core/math.h"
#include "../core/rng.h"
#include "patterns.h"

namespace gx::band {

inline constexpr int kBands = 8;                           // octaves centred on 125 Hz .. 16 kHz
using Bands = std::array<float, kBands>;

// Loops of noise split into octave bands, interleaved, each band at RMS 1. Shared by every engine
// in the process at the same sample rate, and built once (about 40 ms).
struct NoiseTables {
  enum { White, Hats, Cymbals, kSets };
  double sr = 0;
  int size[kSets] = {};                                    // frames, a power of two
  std::vector<float> set[kSets];
  static std::shared_ptr<const NoiseTables> get(double sr);
};

struct Layer {                                             // one noise component
  int set = NoiseTables::White;
  Bands db{}, t60{};                                       // RMS level re full scale; seconds
  float attack = 0;                                        // ms
};
struct Partial { float hz = 0, db = -100, t60 = 0.1f; };
struct Spec {                                              // one instrument of one kit
  static constexpr int kPartials = 6;
  std::array<Partial, kPartials> tone{};
  float sweep = 1, sweepMs = 10;                           // pitch at the strike as a multiple, and how fast it settles
  Layer body, hit;                                         // wires or wash; stick or beater
  float db = 0, pan = 0, room = 0;                         // pan -1 .. 1, room send 0 .. 1
  float touch = 1;                                         // how much a soft hit loses brightness
  bool wide = false;                                       // decorrelated left and right (overheads)
  int bursts = 1;                                          // hand claps: repeated attacks
};
struct RoomSpec { float t60 = 0.3f, damp = 5000, level = 0.2f; };
struct KitSpec {
  std::array<Spec, kInsts> inst;
  RoomSpec room;
  float drive = 0;                                         // dB into the bus saturator
  float squeeze = 0;                                       // bus compression, 0 .. 1
  float jitterMs = 2.5f, jitterDb = 1.0f;                  // how human the player is; 0 for machines
};
const KitSpec& kitSpec(int kit);

class DrumVoice {
 public:
  bool active() const { return left_ > 0; }
  int inst() const { return inst_; }
  int left() const { return left_; }
  bool fading() const { return fadeK_ < 1; }

  void strike(const Spec& s, int inst, float vel, float gain, const NoiseTables& t, uint32_t seed) {
    Rng r(seed);
    const float fs = float(t.sr);
    inst_ = inst;
    const float v = clamp(vel, 0.0f, 1.0f), soft = (1 - v) * s.touch;
    const float g = gain * dbToLin(s.db) * std::pow(v, 1.35f);
    np_ = 0;
    float longest = 0;
    const float tune = 1 + 0.004f * r.bi();
    for (const Partial& p : s.tone) {
      if (p.hz <= 0 || p.db < -60 || p.hz * s.sweep > 0.45f * fs) continue;
      Sine& q = sine_[size_t(np_++)];
      q.inc = p.hz * tune / fs;
      q.ph = 0;
      q.amp = g * dbToLin(p.db + 0.8f * r.bi());
      const float t60 = p.t60 * (1 + 0.06f * r.bi());
      q.dec = std::exp(-6.9078f / (t60 * fs));
      longest = std::max(longest, t60);
    }
    bend_ = (s.sweep - 1) * (1 - 0.5f * soft);
    bendK_ = std::exp(-1000.0f / (std::max(s.sweepMs, 0.1f) * fs));
    const Layer* layers[2] = { &s.body, &s.hit };
    for (int k = 0; k < 2; k++) {
      const Layer& l = *layers[k];
      Noise& q = noise_[k];
      q.on = false;
      float most = 0;
      for (int b = 0; b < kBands; b++) {
        const bool used = l.db[size_t(b)] > -70 && l.t60[size_t(b)] > 0;
        // a softer hit excites less of the top
        const float db = l.db[size_t(b)] - soft * (k ? 3.0f : 1.6f) * float(b) + 0.9f * r.bi();
        const float t60 = std::max(0.002f, l.t60[size_t(b)] * (1 + 0.08f * r.bi()));
        q.env[b] = used ? g * dbToLin(db) : 0.0f;
        q.dec[b] = std::exp(-6.9078f / (t60 * fs));
        if (used) { q.on = true; most = std::max(most, t60); }
      }
      q.tab = t.set[l.set].data();
      q.mask = uint32_t(t.size[l.set] - 1);
      q.pos = r.next() & q.mask;
      q.rise = 1;
      q.riseK = l.attack > 0 ? std::exp(-1000.0f / (l.attack * fs)) : 0.0f;
      longest = std::max(longest, most);
    }
    bursts_ = s.bursts - 1; gap_ = burstAt_ = int(0.0105f * fs);
    if (bursts_ > 0) {                                     // the early ones are cut short
      std::copy(noise_[0].env, noise_[0].env + kBands, burst_);
      for (float& d : noise_[0].dec) d = std::pow(d, 5.0f);
    }
    left_ = int(longest * fs * 1.15f) + 64;                // to -69 dB
    wide_ = s.wide;
    const float a = (clamp(s.pan, -1.0f, 1.0f) + 1) * float(kPi) * 0.25f;
    gl_ = std::cos(a) * 1.41421356f; gr_ = std::sin(a) * 1.41421356f;
    room_ = s.room;
    fade_ = 1; fadeK_ = 1;
  }
  void choke(float ms, double fs) {
    fadeK_ = std::exp(-1000.0f / (ms * float(fs)));
    left_ = std::min(left_, int(ms * 7 * 0.001 * fs) + 1);
  }
  void kill() { left_ = 0; }

  void render(float* L, float* R, float* room, int n) {
    n = std::min(n, left_);
    left_ -= n;
    for (int i = 0; i < n; i++) {
      float m = 0;
      const float bend = 1 + bend_;
      bend_ *= bendK_;
      for (int k = 0; k < np_; k++) {
        Sine& q = sine_[size_t(k)];
        m += q.amp * sine(q.ph);
        q.amp *= q.dec;
        q.ph += q.inc * bend;
        q.ph -= float(int(q.ph));
      }
      if (bursts_ > 0 && --burstAt_ <= 0) {                // the next pair of hands; the last one rings
        std::copy(burst_, burst_ + kBands, noise_[0].env);
        if (--bursts_ == 0) for (float& d : noise_[0].dec) d = std::pow(d, 0.2f);
        burstAt_ = gap_;
      }
      float s = m, wash = 0;                               // the right-hand side: the same tone, another wash
      m += noise_[0].next(wide_ ? &wash : nullptr);
      s += wash;
      if (noise_[1].on) { const float h = noise_[1].next(nullptr); m += h; s += h; }
      if (!wide_) s = m;
      m *= fade_; s *= fade_;
      fade_ *= fadeK_;
      L[i] += m * gl_; R[i] += s * gr_;
      room[i] += m * room_;
    }
  }

  // sin(2 pi x) for x in [0, 1): a folded fifth-order polynomial, 80 dB clean
  static float sine(float x) {
    float t = x < 0.25f ? x : x < 0.75f ? 0.5f - x : x - 1.0f;
    t *= 6.28318531f;
    const float q = t * t;
    return t * (1 + q * (-0.16666589f + q * (0.0083313f - q * 0.00019496f)));
  }

 private:
  struct Sine { float ph = 0, inc = 0, amp = 0, dec = 0; };
  struct Noise {
    bool on = false;
    const float* tab = nullptr;
    uint32_t pos = 0, mask = 0;
    float env[kBands] = {}, dec[kBands] = {}, rise = 0, riseK = 0;
    float next(float* right) {
      if (!on) return 0;
      const float* t = tab + size_t(pos) * kBands;
      float v[kBands];
      for (int b = 0; b < kBands; b++) v[b] = t[b] * env[b];
      const float up = 1 - rise;
      float out = ((v[0] + v[1]) + (v[2] + v[3]) + (v[4] + v[5]) + (v[6] + v[7])) * up;
      if (right) {
        const float* u = tab + size_t((pos + (mask >> 1) + 977) & mask) * kBands;
        for (int b = 0; b < kBands; b++) v[b] = u[b] * env[b];
        *right = ((v[0] + v[1]) + (v[2] + v[3]) + (v[4] + v[5]) + (v[6] + v[7])) * up;
      }
      for (int b = 0; b < kBands; b++) env[b] *= dec[b];
      rise *= riseK;
      pos = (pos + 1) & mask;
      return out;
    }
  };
  std::array<Sine, Spec::kPartials> sine_;
  Noise noise_[2];
  float burst_[kBands] = {};
  int np_ = 0, inst_ = 0, left_ = 0, bursts_ = 0, burstAt_ = 0, gap_ = 0;
  float bend_ = 0, bendK_ = 1, gl_ = 1, gr_ = 1, room_ = 0, fade_ = 1, fadeK_ = 1;
  bool wide_ = false;
};

// The room the kit stands in: two allpass diffusers into an eight-line feedback delay network.
class Room {
 public:
  void prepare(double fs) {
    fs_ = fs;
    static const float ms[kN] = { 11.3f, 13.7f, 17.1f, 19.9f, 23.3f, 27.1f, 31.7f, 36.7f };
    int total = 0;
    for (int k = 0; k < kN; k++) { len_[k] = std::max(8, int(ms[k] * 0.001 * fs)); at_[k] = total; total += len_[k]; }
    static const float dms[2] = { 4.7f, 7.9f };
    for (int k = 0; k < 2; k++) { dlen_[k] = std::max(4, int(dms[k] * 0.001 * fs)); dat_[k] = total; total += dlen_[k]; }
    buf_.assign(size_t(total), 0.0f);
    set({});
    reset();
  }
  void reset() {
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    for (int k = 0; k < kN; k++) { p_[k] = 0; lp_[k] = 0; }
    dp_[0] = dp_[1] = 0;
  }
  void set(const RoomSpec& r) {
    for (int k = 0; k < kN; k++) g_[k] = std::pow(10.0f, -3.0f * float(len_[k]) / (r.t60 * float(fs_)));
    a_ = 1 - std::exp(-float(kTau) * r.damp / float(fs_));
    level_ = r.level;
  }
  void render(const float* in, float* L, float* R, int n) {
    for (int i = 0; i < n; i++) {
      float x = in[i];
      for (int k = 0; k < 2; k++) {
        float& d = buf_[size_t(dat_[k] + dp_[k])];
        const float y = d - 0.62f * x;
        d = x + 0.62f * y;
        x = y;
        if (++dp_[k] >= dlen_[k]) dp_[k] = 0;
      }
      float s[kN], sum = 0;
      for (int k = 0; k < kN; k++) {
        const float y = buf_[size_t(at_[k] + p_[k])];
        lp_[k] += a_ * (y - lp_[k]);
        s[k] = lp_[k] * g_[k];
        sum += s[k];
      }
      sum *= 2.0f / kN;
      for (int k = 0; k < kN; k++) {
        buf_[size_t(at_[k] + p_[k])] = x + s[k] - sum;     // Householder: spreads every echo over all lines
        if (++p_[k] >= len_[k]) p_[k] = 0;
      }
      L[i] += level_ * (s[0] - s[2] + s[4] - s[6]);
      R[i] += level_ * (s[1] - s[3] + s[5] - s[7]);
    }
  }

 private:
  static constexpr int kN = 8;
  double fs_ = 48000;
  std::vector<float> buf_;
  int len_[kN] = {}, at_[kN] = {}, p_[kN] = {}, dlen_[2] = {}, dat_[2] = {}, dp_[2] = {};
  float lp_[kN] = {}, g_[kN] = {}, a_ = 1, level_ = 0;
};

}  // namespace gx::band
