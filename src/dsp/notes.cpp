#include "notes.h"
#include <algorithm>
#include <cmath>
#include "core/math.h"

namespace gx {

namespace {
constexpr float kGamma = 0.5f;           // amplitudes are compressed so quiet strings count

// How strong a plucked string's partials are, in dB, at four places on the neck: the average of
// three electric guitars recorded direct (see docs/listening.md).
constexpr int kPartials = 14;
constexpr float kAnchor[4] = { 40, 56, 70, 82 };
constexpr float kPartialDb[4][kPartials] = {
  { -6, -1, -1, -5, -11, -14, -17, -17, -20, -24, -28, -31, -34, -36 },
  { -4, -1, -3, -12, -17, -19, -21, -21, -23, -27, -31, -34, -38, -40 },
  { -2, -4, -12, -18, -20, -22, -24, -24, -26, -30, -34, -38, -42, -44 },
  { 0, -16, -22, -26, -30, -36, -40, -44, -48, -50, -50, -50, -50, -50 },
};
float partial(float midi, int h) {
  int i = 0;
  while (i < 2 && midi > kAnchor[i + 1]) i++;
  const float t = clamp((midi - kAnchor[i]) / (kAnchor[i + 1] - kAnchor[i]), 0.0f, 1.0f);
  return dbToLin(lerp(kPartialDb[i][h], kPartialDb[i + 1][h], t));
}

// In place, radix 2. tw: exp(-j tau i / max) for i < max / 2.
void fft(std::complex<float>* x, int n, const std::complex<float>* tw, int max) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[i], x[j]);
  }
  for (int len = 2; len <= n; len <<= 1) {
    const int half = len / 2, step = max / len;
    for (int i = 0; i < n; i += len)
      for (int k = 0; k < half; k++) {
        const std::complex<float> w = tw[k * step], b = x[i + k + half];
        const std::complex<float> v(b.real() * w.real() - b.imag() * w.imag(), b.real() * w.imag() + b.imag() * w.real());
        x[i + k + half] = x[i + k] - v;
        x[i + k] += v;
      }
  }
}

float cosine(const float* a, const float* b, int n) {
  float ab = 0, aa = 1e-9f, bb = 1e-9f;
  for (int i = 0; i < n; i++) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
  return ab / std::sqrt(aa * bb);
}
}  // namespace

NoteFinder::NoteFinder() { prepare(48000); }

void NoteFinder::prepare(double sr) {
  decim_ = std::max(1, int(sr / 11025.0));
  fs_ = sr / decim_;
  // windowed-sinc low-pass; what folds back stays above the highest partial used
  const int taps = decim_ == 1 ? 1 : decim_ * 16 + 1;
  fir_.assign(size_t(taps), 1.0f);
  if (taps > 1) {
    const double fc = 0.42 / decim_;
    double sum = 0;
    for (int i = 0; i < taps; i++) {
      const double t = i - (taps - 1) / 2.0, w = 0.42 - 0.5 * std::cos(kTau * i / (taps - 1)) + 0.08 * std::cos(2 * kTau * i / (taps - 1));
      const double v = w * (t == 0 ? 2 * fc : std::sin(kTau * fc * t) / (kPi * t));
      fir_[size_t(i)] = float(v);
      sum += v;
    }
    for (float& v : fir_) v = float(v / sum);
  }
  in_.assign(fir_.size() * 2, 0.0f);

  h_.assign(size_t(kBig) * 4, 0.0f);
  twiddle_.resize(size_t(kBig) / 2);
  for (size_t i = 0; i < twiddle_.size(); i++) twiddle_[i] = std::polar(1.0f, float(-kTau * double(i) / kBig));
  buf_.assign(size_t(kBig), {});
  mag_.assign(size_t(kBig) / 2 + 1, 0.0f);
  for (int s = 0; s < 4; s++) {
    Size& z = sizes_[s];
    z.n = kShort << s;
    z.window.resize(size_t(z.n));
    double sum = 0;
    for (int i = 0; i < z.n; i++) { const double w = 0.5 - 0.5 * std::cos(kTau * (i + 0.5) / z.n); z.window[size_t(i)] = float(w); sum += w; }
    z.gain = float(2.0 / sum);
  }

  atoms_.assign(size_t(kN) * size_t(kGrid), 0.0f);
  const float top = float(0.42 * fs_);
  for (int n = 0; n < kN; n++) {
    float* a = &atoms_[size_t(n) * size_t(kGrid)];
    const float midi = float(NoteFrame::kLow + n), f0 = 440.0f * std::exp2((midi - 69) / 12);
    for (int h = 1; h <= kPartials && f0 * float(h) < top; h++) {
      const float at = (midi + 12 * std::log2(float(h)) - kGridLow) * kPerSemi, g = std::pow(partial(midi, h - 1), kGamma);
      for (int i = std::max(0, int(at) - 5); i <= std::min(kGrid - 1, int(at) + 6); i++) {
        const float d = (float(i) - at) / (0.28f * kPerSemi);
        a[i] = std::max(a[i], g * std::exp(-0.5f * d * d));
      }
    }
  }
  for (int n = 0; n < kN; n++)
    for (int m = 0; m < kN; m++) {
      float s = 0;
      for (int i = 0; i < kGrid; i++) s += atoms_[size_t(n * kGrid + i)] * atoms_[size_t(m * kGrid + i)];
      gram_[size_t(n * kN + m)] = s;
    }
  d_.assign(size_t(kSmall), 0.0f);
  reset();
}

void NoteFinder::reset() {
  std::fill(in_.begin(), in_.end(), 0.0f);
  std::fill(h_.begin(), h_.end(), 0.0f);
  inAt_ = phase_ = hop_ = 0;
  at_ = kBig;
  now_ = kBig; from_ = kBig; struckAt_ = -kBig;
  noise_.assign(size_t(kBig) / 2 + 1, 0.0f);
  flux0_.assign(size_t(kShort) / 2, 0.0f);
  flux1_ = flux0_;
  fluxes_.fill(0);
  for (Grid& g : small_) g.fill(0);
  before_.fill(0); x_.fill(0);
  smallAt_ = 0;
  pending_ = false;
  floor_ = -70;
  tune_ = 0; tuneSum_ = {}; tuneWeight_ = 0;
  frame_ = {};
}

bool NoteFinder::feed(float x) {
  const int taps = int(fir_.size());
  if (!(std::abs(x) <= 8.0f)) x = 0;
  in_[size_t(inAt_)] = in_[size_t(inAt_ + taps)] = x;
  if (++inAt_ == taps) inAt_ = 0;
  if (++phase_ < decim_) return false;
  phase_ = 0;
  float y = 0;
  const float* p = &in_[size_t(inAt_)];
  for (int i = 0; i < taps; i++) y += p[i] * fir_[size_t(i)];
  if (at_ == int(h_.size())) {
    std::copy(h_.end() - kBig, h_.end(), h_.begin());
    at_ = kBig;
  }
  h_[size_t(at_++)] = y;
  now_++;
  if (++hop_ < kHop) return false;
  hop_ = 0;
  analyse();
  return true;
}

void NoteFinder::spectrum(const Size& s) {
  const float* x = &h_[size_t(at_ - s.n)];
  for (int i = 0; i < s.n; i++) buf_[size_t(i)] = { x[i] * s.window[size_t(i)], 0.0f };
  fft(buf_.data(), s.n, twiddle_.data(), kBig);
  for (int i = 0; i <= s.n / 2; i++) mag_[size_t(i)] = std::abs(buf_[size_t(i)]) * s.gain;
}

// Peaks of the spectrum, placed on a grid of quarter semitones at the guitar's own tuning.
void NoteFinder::grid(const Size& s, Grid& out, bool tune) {
  spectrum(s);
  out.fill(0);
  const float hz = float(fs_) / float(s.n);
  const int lo = std::max(2, int(55.0f / hz)), hi = int(0.42f * float(s.n)) - 4;
  float top = 0;
  for (int k = lo; k < hi; k++) top = std::max(top, mag_[size_t(k)]);
  if (top <= 0) return;
  const float least = top * 0.004f;
  const int wide = kBig / s.n;
  double re = 0, im = 0, w = 0;
  for (int k = lo; k < hi; k++) {
    const float b = mag_[size_t(k)], a = mag_[size_t(k - 1)], c = mag_[size_t(k + 1)];
    if (b < least || b < a || b <= c) continue;
    float near = 0;                      // the window's own side lobes are not partials
    for (int j = std::max(0, k - 4); j <= k + 4; j++) near = std::max(near, mag_[size_t(j)]);
    if (b < 0.045f * near || b < 3.0f * noise_[size_t(k * wide)]) continue;
    const float la = std::log(a + 1e-12f), lb = std::log(b + 1e-12f), lc = std::log(c + 1e-12f), den = la - 2 * lb + lc;
    const float d = den < 0 ? clamp(0.5f * (la - lc) / den, -0.5f, 0.5f) : 0.0f;
    const float f = (float(k) + d) * hz, amp = std::exp(lb - 0.25f * (la - lc) * d);
    const float midi = 69 + 12 * std::log2(f / 440.0f), v = std::pow(amp / top, kGamma);
    if (tune && f < 1000 && v > 0.3f) {
      const double t = kTau * double(midi - std::floor(midi));
      re += double(v) * std::cos(t); im += double(v) * std::sin(t); w += double(v);
    }
    const float at = (midi - float(tune_) * 0.01f - kGridLow) * kPerSemi;
    for (int i = std::max(0, int(at) - 4); i <= std::min(kGrid - 1, int(at) + 5); i++) {
      const float q = (float(i) - at) / (0.28f * kPerSemi);
      out[size_t(i)] = std::max(out[size_t(i)], v * std::exp(-0.5f * q * q));
    }
  }
  if (tune && w > 0) {                   // a slow average: bends and vibrato cancel out
    const double keep = 1.0 - 1.0 / (8.0 * frameRate());
    tuneSum_ = tuneSum_ * keep + std::complex<double>(re, im) / w;
    tuneWeight_ = tuneWeight_ * keep + 1;
    if (tuneWeight_ > 8 && std::abs(tuneSum_) > 0.5 * tuneWeight_) {
      double c = 100.0 * std::arg(tuneSum_) / kTau;
      if (c - tune_ > 60) c -= 100;      // near a quarter tone, stay with the name already given
      if (c - tune_ < -60) c += 100;
      tune_ = clamp(c, -60.0, 60.0);
    }
  }
}

// Spectral flux: the summed rise of the log spectrum, against its own recent average.
bool NoteFinder::struck() {
  spectrum(sizes_[0]);
  float flux = 0;
  const int n = kShort / 2;
  for (int k = 2; k < n; k++) {
    const float v = std::log1p(3000.0f * mag_[size_t(k)]);
    flux += std::max(0.0f, v - std::max(flux0_[size_t(k)], flux1_[size_t(k)]));
    flux1_[size_t(k)] = flux0_[size_t(k)];
    flux0_[size_t(k)] = v;
  }
  flux /= float(n);
  float mean = 0;
  for (float f : fluxes_) mean += f;
  mean /= float(fluxes_.size());
  fluxes_[size_t(fluxAt_)] = flux;
  fluxAt_ = (fluxAt_ + 1) % int(fluxes_.size());
  return flux > 0.10f + 1.6f * mean && now_ - struckAt_ > int64_t(0.055 * fs_);
}

void NoteFinder::fit(const Grid& y, bool fresh) {
  std::array<float, size_t(kN)> b;
  for (int n = 0; n < kN; n++) {
    const float* a = &atoms_[size_t(n) * size_t(kGrid)];
    float s = 0;
    for (int i = 0; i < kGrid; i++) s += a[i] * y[size_t(i)];
    // no fundamental, no note: otherwise a fifth would also be a note an octave below
    const float* own = &y[size_t((n + NoteFrame::kLow - kGridLow) * kPerSemi)];
    b[size_t(n)] = std::max({ own[-1], own[0], own[1] }) < 0.06f ? -1.0f : s;
  }
  if (fresh) x_.fill(0);
  for (int pass = 0; pass < 30; pass++)
    for (int n = 0; n < kN; n++) {
      const float* g = &gram_[size_t(n) * size_t(kN)];
      float r = b[size_t(n)] - 0.05f;
      for (int m = 0; m < kN; m++) r -= g[m] * x_[size_t(m)];
      x_[size_t(n)] = std::max(0.0f, x_[size_t(n)] + r / g[n]);
    }
}

// The pitch, if the last `len` samples repeat themselves and their fundamental is really there (two
// strings a fifth apart also repeat, an octave below the lower one).
int NoteFinder::yin(int len) {
  const float* x = &h_[size_t(at_ - len)];
  const int w = len / 2, lo = std::max(2, int(fs_ / 1400)), hi = std::min(w - 2, int(fs_ / 58));
  double run = 0;
  d_[0] = 1;
  for (int t = 1; t <= hi; t++) {
    float s = 0;
    for (int j = 0; j < w; j++) { const float v = x[j] - x[j + t]; s += v * v; }
    run += double(s);
    d_[size_t(t)] = run > 0 ? float(double(s) * t / run) : 1.0f;
  }
  int best = lo;
  for (int t = lo; t <= hi; t++) {
    if (d_[size_t(t)] < d_[size_t(best)]) best = t;
    if (d_[size_t(t)] < 0.1f) { best = t; while (best < hi && d_[size_t(best + 1)] < d_[size_t(best)]) best++; break; }
  }
  if (best <= lo || best >= hi || d_[size_t(best)] > 0.15f) return -1;
  const float a = d_[size_t(best - 1)], b = d_[size_t(best)], c = d_[size_t(best + 1)], den = a - 2 * b + c;
  const float f = float(fs_) / (float(best) + (den > 0 ? 0.5f * (a - c) / den : 0.0f));
  spectrum(sizes_[1]);
  float top = 0;
  for (int k = 4; k < kSmall / 2; k++) top = std::max(top, mag_[size_t(k)]);
  const size_t k = size_t(f * kSmall / float(fs_) + 0.5f);
  if (std::max({ mag_[k - 1], mag_[k], mag_[k + 1] }) < 0.08f * top) return -1;
  return int(std::lround(69 + 12 * std::log2(f / 440.0f) - float(tune_) * 0.01f));
}

// Does this note, with its overtones, account for everything that was found?
bool NoteFinder::alone(int midi) const {
  const int n = midi - NoteFrame::kLow;
  if (n < 0 || n >= kN || x_[size_t(n)] < 0.2f) return false;
  static constexpr int kOver[] = { 0, 12, 19, 24, 28, 31, 34, 36, 38 };       // from the tenth on they lie too close to tell
  float own = 0, all = 0;
  for (int m = 0; m < kN; m++) {
    const float v = x_[size_t(m)] * x_[size_t(m)];
    all += v;
    if (m - n >= 40 || std::find(std::begin(kOver), std::end(kOver), m - n) != std::end(kOver)) own += v;
  }
  return own > 0.85f * all;
}

void NoteFinder::analyse() {
  frame_.onset = false;
  frame_.single = -1;

  double e = 0;
  for (int i = at_ - kShort; i < at_; i++) e += double(h_[size_t(i)]) * h_[size_t(i)];
  frame_.level = float(10 * std::log10(e / kShort + 1e-12));
  // the noise floor: falls at once, creeps up slowly while something is played over it
  floor_ = double(frame_.level) < floor_ ? double(frame_.level) : std::min(-40.0, floor_ + (frame_.sounding ? 0.3 : 6.0) / frameRate());
  frame_.sounding = double(frame_.level) > std::max(-62.0, floor_ + (frame_.sounding ? 8.0 : 12.0));

  if (struck() && frame_.sounding) {
    frame_.onset = true;
    if (!pending_) before_ = small_[size_t(smallAt_)];
    pending_ = true;
    struckAt_ = now_ - kHop;
  }
  if (!frame_.sounding) {
    spectrum(sizes_[3]);
    for (size_t k = 0; k < noise_.size(); k++) noise_[k] += 0.1f * (mag_[k] - noise_[k]);
    frame_.strength.fill(0);
    frame_.age = 0;
    x_.fill(0);
    for (Grid& g : small_) g.fill(0);
    from_ = now_;
    return;
  }

  // Did the notes change? Asked once a stroke has settled, and all the time for changes without one.
  smallAt_ = (smallAt_ + 1) % int(small_.size());
  Grid& newest = small_[size_t(smallAt_)];
  const Grid& oldest = small_[size_t((smallAt_ + 1) % int(small_.size()))];
  grid(sizes_[1], newest, false);
  bool fresh = false;
  if (pending_) {
    if (now_ - struckAt_ >= kSmall * 9 / 10) {
      pending_ = false;
      if (cosine(newest.data(), before_.data(), kGrid) < 0.8f) { from_ = struckAt_; fresh = true; }
    }
  } else if (now_ - from_ > kSmall * 2 && cosine(newest.data(), oldest.data(), kGrid) < 0.6f) {
    from_ = now_ - kSmall;
    fresh = true;
  }

  const int have = int(std::min<int64_t>(now_ - from_, kBig));
  const Size& s = have >= kBig * 7 / 8 ? sizes_[3] : have >= kBig * 7 / 16 ? sizes_[2] : sizes_[1];
  frame_.age = float(double(now_ - from_) / fs_);
  grid(s, y_, s.n == kBig);
  fit(y_, fresh);
  for (int n = 0; n < kN; n++) frame_.strength[size_t(n)] = x_[size_t(n)];

  const int since = int(std::min<int64_t>(now_ - std::max(from_, struckAt_), kSmall));
  if (since >= 384) {
    int midi = yin(since);
    const bool known = !pending_ && have >= kSmall * 9 / 10;
    if (midi < 0 && known) midi = NoteFrame::kLow + int(std::max_element(x_.begin(), x_.end()) - x_.begin());
    if (midi >= 0 && (!known || alone(midi))) frame_.single = midi;
  }
}

}  // namespace gx
