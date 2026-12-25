#include "analysis.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "core/biquad.h"
#include "core/math.h"
#include "core/rng.h"

namespace gx {

// ---------- signals ----------

std::vector<float> pluck(double hz, double seconds, double sr, float vel, float bright, float mute, unsigned seed) {
  const int n = int(seconds * sr);
  std::vector<float> out(size_t(n), 0.0f);
  const double period = sr / hz;
  // the loop filter (a two-point average blended by `s`) adds a fraction of a sample of delay;
  // it is what makes the upper harmonics die away faster than the fundamental
  const double s = clamp(0.5 - 0.22 * double(bright) + 0.1 * double(mute), 0.05, 0.5);     // 0.5 = darkest
  const double loopDelay = period - s;
  const int N = int(std::floor(loopDelay));
  const double frac = loopDelay - N;
  if (N < 2) return out;
  const double ap = (1.0 - frac) / (1.0 + frac);       // all-pass for the fractional part
  // decay: sustain falls with pitch, and a palm mute kills it fast
  const double t60 = (mute > 0 ? 0.25 + 0.5 * (1.0 - double(mute)) : 4.5) * std::pow(110.0 / hz, 0.35);
  const double g = std::pow(10.0, -3.0 * period / (t60 * sr));

  std::vector<double> line(size_t(N), 0.0);
  Rng rng(seed * 2654435761u + 12345u);
  // excitation: a plucked string starts as a triangle, whose harmonics fall at 12 dB per octave;
  // the pickup hears velocity, so 6. Here: noise through a low-pass a little above the fundamental,
  // higher for a harder, brighter pick, then a comb for where along the string it was picked.
  const int pick = std::max(1, int(N * 0.13));
  const double fc = std::min(0.4 * sr, hz * (0.8 + 2.4 * double(bright) * (0.4 + 0.6 * double(vel))));
  const double k = 1.0 - std::exp(-kTau * fc / sr);
  double lp = 0, lp2 = 0;
  for (int pass = 0; pass < 2; pass++)       // second pass removes the start-up transient of the filter
    for (int i = 0; i < N; i++) {
      lp += k * (double(rng.bi()) - lp);
      lp2 += 0.6 * (lp - lp2);
      line[size_t(i)] = lp2;
    }
  for (int i = N - 1; i >= pick; i--) line[size_t(i)] -= 0.9 * line[size_t(i - pick)];
  double mean = 0;
  for (double v : line) mean += v;
  mean /= N;
  double pk = 1e-9;
  for (double& v : line) { v -= mean; pk = std::max(pk, std::abs(v)); }
  for (double& v : line) v *= double(vel) / pk;

  int w = 0;
  double prev = 0, apx = 0, apy = 0;
  // pickup: resonance around 3.6 kHz, then the cable rolls the top off
  Biquad pu;
  pu.set(Bq::Lowpass, 3600, 3.0f, 0, sr);
  Biquad hp;
  hp.set(Bq::Highpass, 60, 0, 0, sr);
  for (int i = 0; i < n; i++) {
    const double x = line[size_t(w)];
    const double f = (1.0 - s) * x + s * prev;      // loop low-pass
    prev = x;
    const double y = ap * f + apx - ap * apy;       // fractional delay
    apx = f; apy = y;
    line[size_t(w)] = y * g;
    if (++w >= N) w = 0;
    out[size_t(i)] = float(hp.tick(pu.tick(x)));
  }
  // a short attack ramp: strings do not start with a step
  const int att = int(0.0015 * sr);
  for (int i = 0; i < att && i < n; i++) out[size_t(i)] *= float(i) / float(att);
  return out;
}

namespace {
double note(int midi) { return 440.0 * std::pow(2.0, (midi - 69) / 12.0); }

void add(std::vector<float>& dst, const std::vector<float>& src, double at, double sr, float gain = 1) {
  const int o = int(at * sr);
  for (size_t i = 0; i < src.size() && size_t(o) + i < dst.size(); i++) dst[size_t(o) + i] += src[i] * gain;
}

// strum: strings a few ms apart, low to high (or the other way on an up-stroke)
void strum(std::vector<float>& dst, const std::vector<int>& notes, double at, double len, double sr, float vel, float bright, bool up, unsigned seed) {
  for (size_t i = 0; i < notes.size(); i++) {
    const size_t k = up ? notes.size() - 1 - i : i;
    add(dst, pluck(note(notes[k]), len, sr, vel * (0.85f + 0.15f * float((seed + unsigned(k) * 7u) % 5u) / 4.0f), bright, 0, seed + unsigned(k) * 13u),
        at + 0.011 * double(i), sr);
  }
}

void normalise(std::vector<float>& x, float peak) {
  float pk = 1e-9f;
  for (float v : x) pk = std::max(pk, std::abs(v));
  for (float& v : x) v *= peak / pk;
}
}  // namespace

Audio phrase(const std::string& kind, double sr, double seconds) {
  Audio a;
  a.sr = sr;
  a.l.assign(size_t(seconds * sr), 0.0f);
  std::vector<float>& x = a.l;
  const std::vector<int> E = { 40, 47, 52, 56, 59, 64 }, A = { 45, 52, 57, 61, 64 }, D = { 50, 57, 62, 66 }, G = { 43, 47, 50, 55, 59, 67 };
  float peak = 0.25f;

  auto chords = [&](double t0, double t1) {
    const std::vector<int>* seq[4] = { &E, &A, &D, &G };
    const double step = 0.5;
    int i = 0;
    for (double t = t0; t < t1 - 0.05; t += step, i++) {
      strum(x, *seq[(i / 2) % 4], t, std::min(1.6, t1 - t), sr, 0.8f, 0.6f, false, unsigned(11 + i));
      if (t + step * 0.5 < t1 - 0.05) strum(x, *seq[(i / 2) % 4], t + step * 0.5, 0.5, sr, 0.5f, 0.7f, true, unsigned(57 + i));
    }
  };
  auto lead = [&](double t0, double t1) {
    const int mel[] = { 64, 67, 69, 71, 72, 71, 69, 67, 76, 74, 72, 71, 69, 71, 72, 76 };
    int i = 0;
    for (double t = t0; t < t1 - 0.05; t += 0.25, i++) add(x, pluck(note(mel[i % 16]), std::min(0.6, t1 - t), sr, 0.85f, 0.55f, 0, unsigned(101 + i)), t, sr);
  };
  auto riff = [&](double t0, double t1) {
    const int root[] = { 40, 40, 43, 40, 45, 40, 43, 47 };
    int i = 0;
    for (double t = t0; t < t1 - 0.05; t += 0.1875, i++) {
      const int r = root[(i / 2) % 8];
      const bool open = i % 4 == 3;
      const double len = open ? 0.36 : 0.18;
      add(x, pluck(note(r), std::min(len, t1 - t), sr, 0.9f, 0.6f, open ? 0.0f : 0.55f, unsigned(211 + i)), t, sr);
      add(x, pluck(note(r + 7), std::min(len, t1 - t), sr, 0.8f, 0.6f, open ? 0.0f : 0.55f, unsigned(311 + i)), t + 0.004, sr);
      if (open) add(x, pluck(note(r + 12), std::min(len, t1 - t), sr, 0.7f, 0.6f, 0, unsigned(411 + i)), t + 0.008, sr);
    }
  };
  auto arp = [&](double t0, double t1, float vel) {
    const int pat[] = { 45, 52, 57, 60, 64, 60, 57, 52, 43, 50, 55, 59, 62, 59, 55, 50 };
    int i = 0;
    for (double t = t0; t < t1 - 0.05; t += 0.1667, i++) add(x, pluck(note(pat[i % 16]), std::min(1.2, t1 - t), sr, vel, 0.5f, 0, unsigned(511 + i)), t, sr);
  };

  auto song = [&] {
    const std::vector<int> Em = { 40, 47, 52, 55, 59, 64 }, C = { 48, 52, 55, 60, 64 };
    const std::vector<int>* seq[4] = { &G, &D, &Em, &C };
    const double bar = 2.4, hits[] = { 0, 0.25, 0.375, 0.625, 0.75, 0.875 };
    int i = 0;
    for (double t = 0.05; t < seconds - 0.05; t += bar, i++)
      for (int h = 0; h < 6; h++) {
        const double at = t + hits[h] * bar, len = (h < 5 ? hits[h + 1] - hits[h] : 0.125) * bar;
        if (at < seconds - 0.05) strum(x, *seq[i % 4], at, std::min(len + 0.01, seconds - at), sr, h == 0 ? 0.9f : 0.6f, 0.45f, h % 3 == 2, unsigned(601 + i * 6 + h));
      }
  };

  if (kind == "chords") chords(0.05, seconds);
  else if (kind == "song") song();
  else if (kind == "lead") lead(0.05, seconds);
  else if (kind == "riff") riff(0.05, seconds);
  else if (kind == "arp") arp(0.05, seconds, 0.7f);
  else if (kind == "soft") { arp(0.05, seconds, 0.45f); peak = 0.065f; }
  else {   // mixed
    const double third = seconds / 3.0;
    chords(0.05, third);
    lead(third, 2 * third);
    riff(2 * third, seconds);
  }
  normalise(x, peak);
  return a;
}

std::vector<float> sine(double hz, double seconds, double sr, float amp) {
  std::vector<float> x(size_t(seconds * sr));
  for (size_t i = 0; i < x.size(); i++) x[i] = amp * float(std::sin(kTau * hz * double(i) / sr));
  return x;
}

std::vector<float> whiteNoise(double seconds, double sr, float amp, unsigned seed) {
  std::vector<float> x(size_t(seconds * sr));
  Rng rng(seed);
  for (float& v : x) v = amp * rng.bi();
  return x;
}

std::vector<float> sweep(double f0, double f1, double seconds, double sr, float amp) {
  std::vector<float> x(size_t(seconds * sr));
  const double k = std::log(f1 / f0);
  for (size_t i = 0; i < x.size(); i++) {
    const double t = double(i) / sr;
    x[i] = amp * float(std::sin(kTau * f0 * seconds / k * (std::exp(t / seconds * k) - 1.0)));
  }
  return x;
}

// ---------- measurement ----------

void fft(std::vector<std::complex<double>>& x, bool inverse) {
  const size_t n = x.size();
  for (size_t i = 1, j = 0; i < n; i++) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[i], x[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    const double ang = kTau / double(len) * (inverse ? 1 : -1);
    const std::complex<double> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<double> w(1);
      for (size_t k = 0; k < len / 2; k++) {
        const std::complex<double> u = x[i + k], v = x[i + k + len / 2] * w;
        x[i + k] = u + v;
        x[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
  if (inverse)
    for (auto& v : x) v /= double(n);
}

std::vector<double> powerSpectrum(const float* x, int n, int size) {
  std::vector<double> acc(size_t(size / 2 + 1), 0.0);
  std::vector<std::complex<double>> buf(static_cast<size_t>(size));
  std::vector<double> win(static_cast<size_t>(size));
  double wsum = 0;
  for (int i = 0; i < size; i++) { win[size_t(i)] = 0.5 - 0.5 * std::cos(kTau * i / size); wsum += win[size_t(i)] * win[size_t(i)]; }
  int frames = 0;
  for (int at = 0; at + size <= n; at += size / 2, frames++) {
    for (int i = 0; i < size; i++) buf[size_t(i)] = double(x[at + i]) * win[size_t(i)];
    fft(buf);
    for (int i = 0; i <= size / 2; i++) acc[size_t(i)] += std::norm(buf[size_t(i)]);
  }
  if (frames)
    for (double& v : acc) v /= double(frames) * wsum;
  return acc;
}

namespace {
struct KWeight {
  double b0, b1, b2, a1, a2, hb1, ha1, ha2;
  explicit KWeight(double fs) {
    {  // high shelf, +4 dB above about 1.7 kHz
      const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
      const double K = std::tan(kPi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
      const double a0 = 1.0 + K / Q + K * K;
      b0 = (Vh + Vb * K / Q + K * K) / a0;
      b1 = 2.0 * (K * K - Vh) / a0;
      b2 = (Vh - Vb * K / Q + K * K) / a0;
      a1 = 2.0 * (K * K - 1.0) / a0;
      a2 = (1.0 - K / Q + K * K) / a0;
    }
    {  // high-pass at 38 Hz
      const double f0 = 38.13547087602444, Q = 0.5003270373238773;
      const double K = std::tan(kPi * f0 / fs);
      const double a0 = 1.0 + K / Q + K * K;
      hb1 = -2.0;
      ha1 = 2.0 * (K * K - 1.0) / a0;
      ha2 = (1.0 - K / Q + K * K) / a0;
    }
  }
  std::vector<double> run(const std::vector<float>& x) const {
    std::vector<double> y(x.size());
    double z1 = 0, z2 = 0, w1 = 0, w2 = 0;
    for (size_t i = 0; i < x.size(); i++) {
      const double v = double(x[i]);
      const double s = b0 * v + z1;
      z1 = b1 * v - a1 * s + z2;
      z2 = b2 * v - a2 * s;
      const double h = s + w1;
      w1 = hb1 * s - ha1 * h + w2;
      w2 = s - ha2 * h;
      y[i] = h;
    }
    return y;
  }
};

double gatedLoudness(const std::vector<std::vector<double>>& ch, double sr) {
  const size_t n = ch.empty() ? 0 : ch[0].size();
  const size_t block = size_t(0.4 * sr), hop = block / 4;
  if (n == 0) return -120;
  std::vector<double> z;
  if (n < block) {
    double e = 0;
    for (const auto& c : ch) for (double v : c) e += v * v;
    z.push_back(e / double(n));
  } else {
    for (size_t at = 0; at + block <= n; at += hop) {
      double e = 0;
      for (const auto& c : ch)
        for (size_t i = at; i < at + block; i++) e += c[i] * c[i];
      z.push_back(e / double(block));
    }
  }
  auto lk = [](double ms) { return ms > 0 ? -0.691 + 10.0 * std::log10(ms) : -120.0; };
  double sum = 0;
  int cnt = 0;
  for (double v : z) if (lk(v) > -70) { sum += v; cnt++; }
  if (!cnt) return -120;
  const double rel = lk(sum / cnt) - 10.0;
  sum = 0; cnt = 0;
  for (double v : z) if (lk(v) > -70 && lk(v) > rel) { sum += v; cnt++; }
  return cnt ? lk(sum / cnt) : -120;
}
}  // namespace

double loudness(const Audio& a) {
  const KWeight k(a.sr);
  std::vector<std::vector<double>> ch;
  ch.push_back(k.run(a.l));
  // a mono signal is heard from both speakers: count it twice, as it would be played
  ch.push_back(a.stereo() ? k.run(a.r) : ch[0]);
  return gatedLoudness(ch, a.sr);
}
double loudness(const std::vector<float>& mono, double sr) {
  Audio a;
  a.sr = sr; a.l = mono;
  return loudness(a);
}

double rmsDb(const float* x, int n) {
  double e = 0;
  for (int i = 0; i < n; i++) e += double(x[i]) * x[i];
  return n > 0 && e > 0 ? 10.0 * std::log10(e / n) : -120.0;
}
double peakDb(const float* x, int n) {
  float p = 0;
  for (int i = 0; i < n; i++) p = std::max(p, std::abs(x[i]));
  return p > 0 ? 20.0 * std::log10(double(p)) : -120.0;
}

Fingerprint fingerprint(const Audio& a) {
  Fingerprint f;
  const int n = a.frames();
  if (n == 0) return f;
  f.lufs = loudness(a);
  f.peak = std::max(peakDb(a.l.data(), n), a.stereo() ? peakDb(a.r.data(), n) : -120.0);
  std::vector<float> mid(a.l);
  double ll = 0, rr = 0, lr = 0;
  if (a.stereo())
    for (int i = 0; i < n; i++) {
      const double L = a.l[size_t(i)], R = a.r[size_t(i)];
      ll += L * L; rr += R * R; lr += L * R;
      mid[size_t(i)] = float(0.5 * (L + R));
    }
  f.width = a.stereo() && ll > 0 && rr > 0 ? clamp(1.0 - lr / std::sqrt(ll * rr), 0.0, 2.0) : 0.0;
  const double rms = std::max(rmsDb(a.l.data(), n), a.stereo() ? rmsDb(a.r.data(), n) : -120.0);
  f.crest = f.peak - rms;
  const int tailN = std::min(n, int(0.5 * a.sr));
  f.tail = rmsDb(mid.data() + (n - tailN), tailN);

  const int size = 8192;
  const std::vector<double> ps = powerSpectrum(mid.data(), n, size);
  double total = 1e-30;
  std::vector<double> e(size_t(Fingerprint::kBands), 1e-30);
  for (int b = 0; b < Fingerprint::kBands; b++) {
    const double fc = 62.5 * std::pow(2.0, b), lo = fc / std::sqrt(2.0), hi = fc * std::sqrt(2.0);
    for (int i = 1; i <= size / 2; i++) {
      const double hz = double(i) * a.sr / size;
      if (hz >= lo && hz < hi) e[size_t(b)] += ps[size_t(i)];
    }
    total += e[size_t(b)];
  }
  for (double v : e) f.bands.push_back(10.0 * std::log10(v / total));
  return f;
}

// ---------- files ----------

namespace {
void put32(std::FILE* f, uint32_t v) { const unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16), (unsigned char)(v >> 24) }; std::fwrite(b, 1, 4, f); }
void put16(std::FILE* f, uint16_t v) { const unsigned char b[2] = { (unsigned char)v, (unsigned char)(v >> 8) }; std::fwrite(b, 1, 2, f); }
}  // namespace

bool writeWav(const std::string& path, const Audio& a, int bits) {
  std::FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const int ch = a.stereo() ? 2 : 1, n = a.frames(), bytes = bits / 8;
  const uint32_t data = uint32_t(n) * uint32_t(ch) * uint32_t(bytes);
  std::fwrite("RIFF", 1, 4, f); put32(f, 36 + data); std::fwrite("WAVE", 1, 4, f);
  std::fwrite("fmt ", 1, 4, f); put32(f, 16);
  put16(f, bits == 32 ? 3 : 1); put16(f, uint16_t(ch)); put32(f, uint32_t(a.sr + 0.5));
  put32(f, uint32_t(a.sr + 0.5) * uint32_t(ch) * uint32_t(bytes)); put16(f, uint16_t(ch * bytes)); put16(f, uint16_t(bits));
  std::fwrite("data", 1, 4, f); put32(f, data);
  std::vector<unsigned char> buf;
  buf.reserve(size_t(data));
  for (int i = 0; i < n; i++) {
    for (int c = 0; c < ch; c++) {
      const float v = c ? a.r[size_t(i)] : a.l[size_t(i)];
      if (bits == 32) {
        unsigned char b[4];
        std::memcpy(b, &v, 4);
        buf.insert(buf.end(), b, b + 4);
      } else {
        const double s = clamp(double(v), -1.0, 1.0);
        const int32_t q = int32_t(std::lround(s * (bits == 16 ? 32767.0 : 8388607.0)));
        buf.push_back((unsigned char)(q & 0xFF));
        buf.push_back((unsigned char)((q >> 8) & 0xFF));
        if (bits == 24) buf.push_back((unsigned char)((q >> 16) & 0xFF));
      }
    }
  }
  const bool ok = std::fwrite(buf.data(), 1, buf.size(), f) == buf.size();
  std::fclose(f);
  return ok;
}

bool readWav(const std::string& path, Audio& a, std::string* error) {
  auto fail = [&](const char* m) { if (error) *error = m; return false; };
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return fail("cannot open file");
  std::vector<unsigned char> d;
  unsigned char tmp[65536];
  size_t got;
  while ((got = std::fread(tmp, 1, sizeof tmp, f)) > 0) d.insert(d.end(), tmp, tmp + got);
  std::fclose(f);
  auto u32 = [&](size_t o) { return uint32_t(d[o]) | uint32_t(d[o + 1]) << 8 | uint32_t(d[o + 2]) << 16 | uint32_t(d[o + 3]) << 24; };
  auto u16 = [&](size_t o) { return uint16_t(d[o] | d[o + 1] << 8); };
  if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) return fail("not a WAV file");
  int fmt = 0, ch = 0, bits = 0;
  uint32_t rate = 0;
  size_t pos = 12, dataAt = 0, dataLen = 0;
  while (pos + 8 <= d.size()) {
    const uint32_t len = u32(pos + 4);
    if (std::memcmp(d.data() + pos, "fmt ", 4) == 0 && pos + 24 <= d.size()) {
      fmt = u16(pos + 8); ch = u16(pos + 10); rate = u32(pos + 12); bits = u16(pos + 22);
      if (fmt == 0xFFFE && pos + 34 <= d.size()) fmt = u16(pos + 32);   // WAVE_FORMAT_EXTENSIBLE
    } else if (std::memcmp(d.data() + pos, "data", 4) == 0) {
      dataAt = pos + 8;
      dataLen = std::min(size_t(len), d.size() - dataAt);
      break;
    }
    pos += 8 + size_t(len) + (len & 1);
  }
  if (!dataAt || ch < 1 || !rate) return fail("no audio data");
  const int bytes = bits / 8;
  if (!((fmt == 1 && (bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && bits == 32))) return fail("unsupported sample format");
  const size_t n = dataLen / size_t(bytes * ch);
  a.sr = rate;
  a.l.assign(n, 0.0f);
  a.r.assign(ch > 1 ? n : 0, 0.0f);
  for (size_t i = 0; i < n; i++) {
    for (int c = 0; c < std::min(ch, 2); c++) {
      const size_t o = dataAt + (i * size_t(ch) + size_t(c)) * size_t(bytes);
      float v = 0;
      if (fmt == 3) std::memcpy(&v, d.data() + o, 4);
      else if (bits == 16) v = float(int16_t(u16(o))) / 32768.0f;
      else if (bits == 24) v = float(int32_t(uint32_t(d[o]) << 8 | uint32_t(d[o + 1]) << 16 | uint32_t(d[o + 2]) << 24) >> 8) / 8388608.0f;
      else v = float(double(int32_t(u32(o))) / 2147483648.0);
      (c ? a.r : a.l)[i] = v;
    }
  }
  return true;
}

}  // namespace gx
