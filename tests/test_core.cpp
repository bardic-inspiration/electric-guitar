// The building blocks: filters, oversampling, shapers, the tone stack, pitch shifting, parameters,
// JSON, tuner, logging, measurement.
#include <complex>
#include <filesystem>
#include <fstream>
#include <thread>
#include "analysis.h"
#include "core/biquad.h"
#include "core/delayline.h"
#include "core/halfband.h"
#include "core/limiter.h"
#include "core/pitchshift.h"
#include "core/shaper.h"
#include "core/smooth.h"
#include "core/tonestack.h"
#include "json.h"
#include "log.h"
#include "param.h"
#include "test.h"
#include "tuner.h"

using namespace gx;

namespace {
// level of a steady sine after a filter, in dB
template <class F>
double sineGainDb(F&& tick, double hz, double fs) {
  const int n = int(fs * 0.5);
  double e = 0;
  int cnt = 0;
  for (int i = 0; i < n; i++) {
    const double y = tick(std::sin(kTau * hz * i / fs));
    if (i > n / 2) { e += y * y; cnt++; }
  }
  return 10.0 * std::log10(2.0 * e / cnt + 1e-30);
}
}  // namespace

TEST(core, biquad_matches_its_formula) {
  const double fs = 48000;
  const struct { Bq type; double f, q, g; } cases[] = {
    { Bq::Lowpass, 1000, -3, 0 }, { Bq::Highpass, 300, 6, 0 }, { Bq::Bandpass, 800, 2, 0 }, { Bq::Peaking, 1200, 0.9, 7 },
    { Bq::Lowshelf, 110, 1, -9 }, { Bq::Highshelf, 3200, 1, 8 }, { Bq::Notch, 500, 4, 0 }, { Bq::Allpass, 700, 1, 0 },
  };
  for (const auto& c : cases) {
    const BiquadCoefs k = BiquadCoefs::make(c.type, c.f, c.q, c.g, fs);
    for (double hz : { 60.0, 250.0, 1000.0, 4000.0, 12000.0 }) {
      if (c.type == Bq::Notch && std::abs(hz - c.f) < 100) continue;
      Biquad b;
      b.set(k);
      CHECK_NEAR(sineGainDb([&](double x) { return b.tick(x); }, hz, fs), k.magDb(hz, fs), 0.05);
    }
  }
  // the conventions modules rely on: Q in dB for low/high-pass, plain Q for the rest
  CHECK_NEAR(BiquadCoefs::make(Bq::Lowpass, 1000, -3.0103, 0, fs).magDb(1000, fs), -3.01, 0.02);
  CHECK_NEAR(BiquadCoefs::make(Bq::Peaking, 800, 0.9, 6, fs).magDb(800, fs), 6.0, 0.01);
  CHECK_NEAR(BiquadCoefs::make(Bq::Lowshelf, 110, 1, -9, fs).magDb(10, fs), -9.0, 0.1);
  CHECK_NEAR(BiquadCoefs::make(Bq::Highshelf, 3200, 1, 8, fs).magDb(20000, fs), 8.0, 0.1);
}

TEST(core, halfband_is_transparent_in_band_and_rejects_images) {
  Halfband up, dn;
  up.design(6, 0.1); dn.design(6, 0.1);
  const double fs = 48000;
  // up then down is unity for anything a guitar produces
  for (double hz : { 100.0, 1000.0, 8000.0, 15000.0 })
    CHECK_NEAR(sineGainDb([&](double x) { up.up(x); return dn.down(up.s0, up.s1); }, hz, fs), 0.0, 0.02);
  // decimating: a tone above the new Nyquist must not fold down
  Halfband d2;
  d2.design(6, 0.1);
  const double fs2 = 96000;
  for (double hz : { 30000.0, 36000.0, 44000.0 }) {
    double e = 0;
    const int n = 48000;
    for (int i = 0; i < n; i++) {
      const double a = std::sin(kTau * hz * (2 * i) / fs2), b = std::sin(kTau * hz * (2 * i + 1) / fs2);
      const double y = d2.down(a, b);
      if (i > n / 2) e += y * y;
    }
    CHECK_MSG(10 * std::log10(2 * e / (n / 2) + 1e-30) < -60, "%.0f Hz leaks at %.1f dB", hz, 10 * std::log10(2 * e / (n / 2) + 1e-30));
  }
}

TEST(core, adaa_cuts_aliasing) {
  ShaperTable hard([](double v) { return clamp(v, -1.0, 1.0); }, 8.0, 4096, false);
  const double fs = 48000, hz = 4186.0;   // a high note, driven hard
  const int n = 1 << 15;
  auto junk = [&](bool adaa) {
    std::vector<float> y(static_cast<size_t>(n));
    Adaa a;
    for (int i = 0; i < n; i++) {
      const double v = 8.0 * std::sin(kTau * hz * i / fs);
      y[size_t(i)] = float(adaa ? a.tick(hard, v) : hard.fv(v));
    }
    const std::vector<double> ps = powerSpectrum(y.data(), n, 8192);
    double off = 0, total = 0;
    for (size_t k = 8; k < ps.size(); k++) {
      const double f = double(k) * fs / 8192.0, r = std::fmod(f, hz);
      total += ps[k];
      if (std::min(r, hz - r) > 40.0) off += ps[k];     // not a harmonic: an alias
    }
    return 10 * std::log10(off / total + 1e-30);
  };
  const double plain = junk(false), aa = junk(true);
  CHECK_MSG(aa < plain - 8.0, "plain %.1f dB, ADAA %.1f dB", plain, aa);
  // and it is still the same curve: small signals pass at unity, large ones stop at the rail
  Adaa a;
  double pk = 0;
  for (int i = 0; i < 4800; i++) pk = std::max(pk, std::abs(a.tick(hard, 0.1 * std::sin(kTau * 200.0 * i / fs))));
  CHECK_NEAR(pk, 0.1, 0.001);
  for (int i = 0; i < 4800; i++) CHECK(std::abs(a.tick(hard, 50.0 * std::sin(kTau * 200.0 * i / fs))) <= 1.0 + 1e-9);
}

TEST(core, delay_line_reads_what_was_written) {
  DelayLine d;
  d.resize(1000);
  for (int i = 0; i < 3000; i++) d.write(float(i));
  CHECK_NEAR(d.at(1), 2999, 0);
  CHECK_NEAR(d.at(500), 2500, 0);
  CHECK_NEAR(d.linear(10.25), 2999 - 9.25, 1e-3);
  CHECK_NEAR(d.cubic(100.5), 3000 - 100.5, 1e-3);    // cubic(d): d samples behind the write position
  CHECK(d.size() >= 1000);
}

// Nodal analysis of the tone stack, independent of the closed form in tonestack.h.
static std::complex<double> toneStackNodal(const ToneStackParts& c, double t, double m, double l, double hz) {
  using C = std::complex<double>;
  const C s(0, kTau * hz);
  enum { A, OUT, B, CN, M, W, N };
  C Y[N][N] = {}, I[N] = {};
  auto stamp = [&](int a, int b, C y) {     // -1 = input (1 V), -2 = ground
    if (a >= 0) { Y[a][a] += y; if (b >= 0) Y[a][b] -= y; else if (b == -1) I[a] += y; }
    if (b >= 0) { Y[b][b] += y; if (a >= 0) Y[b][a] -= y; else if (a == -1) I[b] += y; }
  };
  auto R = [](double r) { return std::complex<double>(1.0 / std::max(r, 1e-3), 0); };
  stamp(-1, A, s * c.C1);
  stamp(A, OUT, R((1 - t) * c.R1));
  stamp(OUT, B, R(t * c.R1));
  stamp(B, M, R(l * c.R2));
  stamp(M, W, R((1 - m) * c.R3));
  stamp(W, -2, R(m * c.R3));
  stamp(-1, CN, R(c.R4));
  stamp(CN, B, s * c.C2);
  stamp(CN, W, s * c.C3);
  // Gaussian elimination
  for (int i = 0; i < N; i++) {
    int p = i;
    for (int r = i + 1; r < N; r++) if (std::abs(Y[r][i]) > std::abs(Y[p][i])) p = r;
    std::swap(I[i], I[p]);
    for (int k = 0; k < N; k++) std::swap(Y[i][k], Y[p][k]);
    for (int r = i + 1; r < N; r++) {
      const C f = Y[r][i] / Y[i][i];
      for (int k = i; k < N; k++) Y[r][k] -= f * Y[i][k];
      I[r] -= f * I[i];
    }
  }
  C V[N];
  for (int i = N - 1; i >= 0; i--) {
    C acc = I[i];
    for (int k = i + 1; k < N; k++) acc -= Y[i][k] * V[k];
    V[i] = acc / Y[i][i];
  }
  return V[OUT];
}

TEST(core, tone_stack_matches_the_circuit) {
  const ToneStackParts parts[] = {
    { 250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9 },    // blackface
    { 250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9 },        // tweed
    { 220e3, 1e6, 22e3, 33e3, 470e-12, 22e-9, 22e-9 },        // British
  };
  const double knobs[][3] = { { 0.5, 0.5, 0.5 }, { 0.1, 0.9, 0.2 }, { 0.9, 0.1, 0.8 }, { 0.3, 0.6, 0.05 }, { 0.75, 0.25, 0.97 } };
  for (const auto& p : parts)
    for (const auto& k : knobs)
      for (double hz : { 40.0, 100.0, 250.0, 600.0, 1500.0, 4000.0, 10000.0 }) {
        const double want = 20 * std::log10(std::abs(toneStackNodal(p, k[0], k[1], k[2], hz)));
        CHECK_NEAR(toneStackAnalogDb(p, k[0], k[1], k[2], hz), want, 0.01);
      }
  // the digital filter follows the analogue one (bilinear, at the amp's 4x rate)
  ToneStack ts;
  ts.set(parts[0], 0.6, 0.4, 0.3, 192000);
  for (double hz : { 80.0, 400.0, 2000.0, 8000.0 }) CHECK_NEAR(ts.magDb(hz, 192000), toneStackAnalogDb(parts[0], 0.6, 0.4, 0.3, hz), 0.15);
  // and its time-domain output agrees with its own response
  for (double hz : { 100.0, 1000.0, 5000.0 }) {
    ts.reset();
    CHECK_NEAR(sineGainDb([&](double x) { return ts.tick(x); }, hz, 192000), ts.magDb(hz, 192000), 0.05);
  }
}

TEST(core, pitch_shifter_lands_on_the_note) {
  const double fs = 48000;
  for (double semis : { 12.0, -12.0, 7.0, -5.0 }) {
    PitchShifter ps;
    ps.prepare(fs);
    ps.setRatio(std::pow(2.0, semis / 12.0));
    const int n = 1 << 16;
    std::vector<float> y(static_cast<size_t>(n));
    for (int i = 0; i < n; i++) y[size_t(i)] = ps.tick(float(0.3 * std::sin(kTau * 220.0 * i / fs)));
    const std::vector<double> sp = powerSpectrum(y.data() + 8192, n - 8192, 16384);
    size_t best = 1;
    for (size_t k = 1; k < sp.size(); k++) if (sp[k] > sp[best]) best = k;
    const double got = double(best) * fs / 16384.0, want = 220.0 * std::pow(2.0, semis / 12.0);
    CHECK_NEAR(got, want, 4.0);
    CHECK_NEAR(rmsDb(y.data() + 8192, n - 8192), -13.5, 2.5);   // level kept (a 0.3 sine is -13.5 dB)
  }
}

TEST(core, limiter_holds_the_ceiling) {
  Limiter lim;
  lim.prepare(48000);
  std::vector<float> l(4800), r(4800);
  for (size_t i = 0; i < l.size(); i++) { l[i] = float(3.0 * std::sin(kTau * 441.0 * double(i) / 48000)); r[i] = -0.5f * l[i]; }
  const float mn = lim.process(l.data(), r.data(), int(l.size()));
  for (size_t i = 0; i < l.size(); i++) CHECK(std::abs(l[i]) <= Limiter::kCeiling + 1e-6f && std::abs(r[i]) <= Limiter::kCeiling + 1e-6f);
  CHECK_NEAR(mn, Limiter::kCeiling / 3.0f, 0.01);
  // quiet material is left exactly alone
  lim.reset();
  std::vector<float> a(480, 0.25f), b(480, -0.25f);
  lim.process(a.data(), b.data(), 480);
  CHECK(a[100] == 0.25f && b[479] == -0.25f);
}

TEST(core, smoothing_snaps_first_then_glides) {
  Smooth s;
  s.setTime(0.02, 1500);
  s.reset();
  s.tick(0.8f, 32);
  CHECK_NEAR(s.step(), 0.8, 1e-6);          // first value after a reset is the target itself
  s.tick(0.0f, 32);
  float v = 0;
  for (int i = 0; i < 32; i++) v = s.step();
  CHECK(v < 0.8f && v > 0.7f);              // then it moves gradually
  for (int k = 0; k < 600; k++) { s.tick(0.0f, 32); for (int i = 0; i < 32; i++) v = s.step(); }
  CHECK_NEAR(v, 0.0, 1e-4);
}

TEST(core, parameters_map_and_print_like_the_web_version) {
  const ParamDef lin = pLin("x", "X", -12, 24, 0, Unit::dB, 0.5f);
  const ParamDef lg = pLog("f", "F", 20, 2000, 380, Unit::Ms);
  const ParamDef opt = pOpt("m", "M", { "OD", "CRUNCH", "DIST" }, 1);
  for (float n : { 0.0f, 0.25f, 0.5f, 1.0f }) {
    CHECK_NEAR(toNorm(lin, fromNorm(lin, n)), n, 0.02);
    CHECK_NEAR(toNorm(lg, fromNorm(lg, n)), n, 1e-4);
  }
  CHECK_NEAR(fit(lin, 3.26f), 3.5, 1e-6);
  CHECK_NEAR(fit(lin, 99), 24, 0);
  CHECK_NEAR(fromNorm(lg, 0.5f), 200, 0.01);
  CHECK(optionIndex(opt, "DIST") == 2 && optionIndex(opt, "nope") == -1);
  CHECK(show(opt, 2) == "DIST");
  CHECK(formatUnit(Unit::dB, -62) == "\xE2\x88\x92" "62dB");
  CHECK(formatUnit(Unit::dB, 6) == "+6.0dB");
  CHECK(formatUnit(Unit::dB, 0) == "0.0dB");
  CHECK(formatUnit(Unit::Ms, 4.25f) == "4.3ms" || formatUnit(Unit::Ms, 4.25f) == "4.2ms");
  CHECK(formatUnit(Unit::Ms, 120) == "120ms");
  CHECK(formatUnit(Unit::Ms, 1500) == "1.50s");
  CHECK(formatUnit(Unit::Hz, 5500) == "5.5k");
  CHECK(formatUnit(Unit::Hz, 0.8f) == "0.80Hz");
  CHECK(formatUnit(Unit::Ratio, 4) == "4.0:1");
  CHECK(formatUnit(Unit::Q, 4) == "Q4.0");
  CHECK(formatUnit(Unit::Pct, 0.6f) == "60%");
  CHECK(formatUnit(Unit::BiPct, 0.6f) == "+60%");
  CHECK(formatUnit(Unit::Semi, 12) == "+12st");
}

TEST(core, json_round_trips) {
  const char* text = R"({ "a": [1, 2.5, -3e2, true, null], // comment
    "s": "q\"uote \u00e9 \ud83c\udfb8", "o": { "k": false, }, })";
  json::Value v;
  std::string err;
  CHECK_MSG(json::parse(text, v, &err), "%s", err.c_str());
  CHECK(v.find("a") && v.find("a")->a.size() == 5);
  CHECK_NEAR(v.find("a")->a[2].n, -300, 0);
  CHECK(v.str("s") == "q\"uote \xC3\xA9 \xF0\x9F\x8E\xB8");
  CHECK(v.find("o")->flag("k", true) == false);
  json::Value again;
  CHECK(json::parse(json::dump(v), again, &err));
  CHECK(json::dump(again, -1) == json::dump(v, -1));
  CHECK(!json::parse("{ \"a\": ", v, &err) && !err.empty());
  CHECK(!json::parse("[1, 2] x", v, &err));
  CHECK(!json::parse("{ \"a\" 1 }", v, &err));
}

TEST(core, tuner_reads_open_strings) {
  Tuner t;
  const double fs = 48000;
  const struct { double hz; const char* name; } strings[] = { { 73.42, "D2" }, { 82.41, "E2" }, { 110.0, "A2" }, { 146.83, "D3" }, { 196.0, "G3" }, { 246.94, "B3" }, { 329.63, "E4" }, { 659.26, "E5" } };
  for (const auto& s : strings) {
    const std::vector<float> x = pluck(s.hz, 0.5, fs, 0.8f, 0.6f, 0, 3);
    const Pitch p = t.detect(x.data() + 4800, 4096, fs);
    CHECK_MSG(p.valid && p.name == s.name, "%.2f Hz read as %s", s.hz, p.name.c_str());
    CHECK_MSG(std::abs(p.cents) < 6, "%.2f Hz is %.1f cents off", s.hz, double(p.cents));
  }
  // a string 20 cents flat reads 20 cents flat
  const std::vector<float> flat = sine(110.0 * std::pow(2.0, -20.0 / 1200.0), 0.3, fs, 0.2f);
  const Pitch p = t.detect(flat.data(), 4096, fs);
  CHECK(p.valid && p.name == "A2");
  CHECK_NEAR(p.cents, -20, 1.5);
  const std::vector<float> quiet(4096, 0.0005f);
  CHECK(!t.detect(quiet.data(), 4096, fs).valid);
}

TEST(core, loudness_meter_is_calibrated) {
  // a 997 Hz sine at -20 dBFS in both channels reads -20 LUFS (ITU-R BS.1770)
  Audio a;
  a.sr = 48000;
  a.l = sine(997, 3, 48000, 0.1f);
  a.r = a.l;
  CHECK_NEAR(loudness(a), -20.0, 0.1);
  a.sr = 44100;
  a.l = sine(997, 3, 44100, 0.1f);
  a.r = a.l;
  CHECK_NEAR(loudness(a), -20.0, 0.1);
  // gain in, gain out
  for (float& v : a.l) v *= 0.5f;
  for (float& v : a.r) v *= 0.5f;
  CHECK_NEAR(loudness(a), -26.02, 0.1);
}

TEST(core, wav_round_trips) {
  namespace fs = std::filesystem;
  const fs::path p = fs::temp_directory_path() / "gx_test_roundtrip.wav";
  Audio a = phrase("lead", 48000, 0.5);
  a.r = a.l;
  for (float& v : a.r) v *= -0.5f;
  for (int bits : { 16, 24, 32 }) {
    CHECK(writeWav(p.string(), a, bits));
    Audio b;
    std::string err;
    CHECK_MSG(readWav(p.string(), b, &err), "%s", err.c_str());
    CHECK(b.frames() == a.frames() && b.stereo() && b.sr == 48000);
    double worst = 0;
    for (int i = 0; i < a.frames(); i++) worst = std::max(worst, double(std::abs(a.l[size_t(i)] - b.l[size_t(i)]) + std::abs(a.r[size_t(i)] - b.r[size_t(i)])));
    CHECK(worst < (bits == 16 ? 1e-4 : 1e-6));
  }
  std::error_code ec;
  fs::remove(p, ec);
}

TEST(core, log_writes_from_any_thread_and_keeps_few_sessions) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "gx_test_logs";
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  for (int i = 0; i < 6; i++) std::ofstream(dir / ("session-2000010" + std::to_string(i) + "-000000.jsonl")) << "{}\n";
  Log& log = Log::get();
  log.setLevel(LogLevel::Info);
  CHECK(log.open(dir.string(), 4));
  std::thread audio([&] { for (int i = 0; i < 50; i++) log.rt(LogLevel::Warn, "overrun", float(i), 64); });
  logf(LogLevel::Info, "test", "hello %d \"quoted\"", 7);
  logf(LogLevel::Debug, "test", "not shown at this level");
  audio.join();
  log.flush();
  const std::string path = log.path();
  const std::vector<std::string> tail = log.tail(100);
  log.close();
  int sessions = 0;
  for (const auto& e : fs::directory_iterator(dir)) sessions += e.path().extension() == ".jsonl";
  CHECK(sessions == 4);
  std::ifstream f(path);
  std::string line;
  int lines = 0, overruns = 0, hello = 0, debug = 0;
  while (std::getline(f, line)) {
    lines++;
    json::Value v;
    CHECK(json::parse(line, v));            // every line is one JSON object
    overruns += v.str("msg") == "overrun" && v.str("src") == "audio";
    hello += v.str("msg") == "hello 7 \"quoted\"";
    debug += v.str("lvl") == "debug";
  }
  CHECK(overruns == 50 && hello == 1 && debug == 0 && lines == 51);
  CHECK(tail.size() == 51);
  fs::remove_all(dir, ec);
}
