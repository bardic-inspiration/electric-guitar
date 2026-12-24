// Low-latency pitch shifter. One read tap moves through a delay line faster or slower than the
// write head; when it runs out of room it is spliced, by a short crossfade, onto a second tap a
// little further away. The splice distance is chosen by correlation so the two taps line up
// waveform-on-waveform (ideally one whole period of the note apart), which removes most of the
// warble a blind crossfade produces. Delay through the shifter is a few milliseconds and depends
// on the note; the dry signal is untouched.
#pragma once
#include <vector>
#include "delayline.h"
#include "math.h"

namespace gx {

class PitchShifter {
 public:
  void prepare(double sr) {
    sr_ = sr;
    buf_.resize(int(0.14 * sr));
    dMin_ = 0.0015 * sr;
    jMin_ = int(0.005 * sr); jMax_ = int(0.025 * sr); jDef_ = int(0.012 * sr); jTrig_ = 0.014 * sr;
    win_ = int(0.012 * sr);
    xfMax_ = 0.008 * sr;
    stride_ = std::max(2, int(sr / 24000.0 + 0.5));
    scratch_.assign(size_t(jMax_ + win_ + 8), 0.0f);
    score_.assign(size_t(jMax_ + 8), 0.0f);
    reset();
  }
  void reset() {
    buf_.clear();
    dA_ = dMin_ + jDef_ * 0.5; dB_ = dA_;
    fading_ = false; xf_ = 0; xfInc_ = 0;
  }
  // 2 = an octave up, 0.5 = an octave down
  void setRatio(double r) { rate_ = clamp(r, 0.24, 4.1) - 1.0; }

  inline float tick(float x) {
    buf_.write(x);
    dA_ -= rate_;
    if (fading_) {
      dB_ -= rate_;
      xf_ += xfInc_;
      if (xf_ >= 1.0) { dA_ = dB_; fading_ = false; }
    } else if (rate_ > 1e-7) {
      if (dA_ < dMin_ + fadeLen() * rate_ + 2.0) splice(true);
    } else if (rate_ < -1e-7) {
      if (dA_ > dMin_ + jTrig_) splice(false);
    }
    const double lim = double(buf_.size() - 8);
    dA_ = clamp(dA_, 3.0, lim);
    float y = buf_.cubic(dA_);
    if (fading_) {
      dB_ = clamp(dB_, 3.0, lim);
      const float t = 0.5f - 0.5f * std::cos(float(kPi * xf_));
      y += (buf_.cubic(dB_) - y) * t;
    }
    return y;
  }

 private:
  double fadeLen() const { return std::min(xfMax_, 0.6 * jMin_ / std::max(std::abs(rate_), 1e-6)); }

  void splice(bool up) {
    const int dr = int(dA_ + 0.5);
    int lag;
    if (up) {
      // candidates lie further back in time: delays dr .. dr + jMax + win
      const int span = jMax_ + win_;
      for (int k = 0; k < span; k++) scratch_[size_t(k)] = buf_.at(dr + k);
      lag = search(0, +1, jMin_, jMax_, true);
      dB_ = dA_ + lag;
    } else {
      // candidates are more recent: delays dr - hi .. dr + win
      const int hi = std::min(jMax_, int(dA_ - dMin_) - 2);
      if (hi <= jMin_) { lag = std::max(1, hi); }
      else {
        const int span = hi + win_;
        for (int k = 0; k < span; k++) scratch_[size_t(k)] = buf_.at(dr - hi + k);
        lag = search(hi, -1, jMin_, hi, false);
      }
      dB_ = dA_ - lag;
    }
    fading_ = true; xf_ = 0;
    xfInc_ = 1.0 / std::max(8.0, fadeLen());
  }

  // Normalised correlation of the window at scratch[ref..] against scratch[ref + dir*lag ..],
  // for lag in [lo, hi]. Returns the lag to jump by.
  int search(int ref, int dir, int lo, int hi, bool preferSmall) {
    const int st = stride_;
    const float* r = scratch_.data() + ref;
    double eRef = 1e-9;
    for (int i = 0; i < win_; i += st) eRef += double(r[i]) * r[i];
    float best = -2;
    int bestLag = clamp(jDef_, lo, hi);
    for (int lag = lo; lag <= hi; lag += st) {
      const float* c = scratch_.data() + ref + dir * lag;
      float dot = 0, e = 1e-9f;
      for (int i = 0; i < win_; i += st) { dot += r[i] * c[i]; e += c[i] * c[i]; }
      const float nc = dot / std::sqrt(float(eRef) * e);
      score_[size_t(lag)] = nc;
      if (nc > best) { best = nc; bestLag = lag; }
    }
    if (best < 0.3f) return clamp(jDef_, lo, hi);     // noise or silence: nothing to line up with
    // among the good matches take the nearest (smallest jump keeps the delay short when shifting
    // up) or the farthest (largest jump wins the most delay back when shifting down)
    const float ok = best - 0.05f;
    auto peak = [&](int lag) {
      const float v = score_[size_t(lag)];
      const float a = lag - st >= lo ? score_[size_t(lag - st)] : -2.0f, b = lag + st <= hi ? score_[size_t(lag + st)] : -2.0f;
      return v >= ok && v >= a && v >= b;
    };
    if (preferSmall) { for (int lag = lo; lag <= hi; lag += st) if (peak(lag)) return lag; }
    else { const int top = lo + ((hi - lo) / st) * st; for (int lag = top; lag >= lo; lag -= st) if (peak(lag)) return lag; }
    return bestLag;
  }

  double sr_ = 48000, dMin_ = 72, jTrig_ = 672, xfMax_ = 384;
  int jMin_ = 240, jMax_ = 1200, jDef_ = 576, win_ = 576, stride_ = 2;
  DelayLine buf_;
  std::vector<float> scratch_, score_;
  double dA_ = 0, dB_ = 0, rate_ = 0, xf_ = 0, xfInc_ = 0;
  bool fading_ = false;
};

}  // namespace gx
