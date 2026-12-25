// The listening feature: notes, chords, key, progressions. The sounds are the string model's; how it
// does on recorded guitars is in docs/listening.md.
#include <algorithm>
#include <chrono>
#include <functional>
#include "core/math.h"
#include "core/rng.h"
#include "listener.h"
#include "util.h"

using namespace gxt;

namespace {
struct Strum { double at, len; std::vector<int> notes; };

std::vector<float> play(const std::vector<Strum>& part, double seconds, double sr = 48000, double cents = 0, bool hum = true) {
  std::vector<float> x(size_t(seconds * sr), 0.0f);
  unsigned seed = 1;
  for (const Strum& s : part)
    for (size_t k = 0; k < s.notes.size(); k++) {
      const std::vector<float> n = pluck(440.0 * std::pow(2.0, (s.notes[k] - 69 + cents / 100) / 12.0), s.len, sr, 0.8f, 0.45f, 0, seed++);
      const size_t o = size_t((s.at + 0.009 * double(k)) * sr), fade = size_t(0.012 * sr);
      for (size_t i = 0; i < n.size() && o + i < x.size(); i++) x[o + i] += n[i] * std::min(1.0f, float(n.size() - i) / float(fade));
    }
  float pk = 1e-6f;
  for (float v : x) pk = std::max(pk, std::abs(v));
  Rng rng(5);
  for (size_t i = 0; i < x.size(); i++) {
    x[i] *= 0.2f / pk;
    if (hum) x[i] += 0.0006f * float(std::sin(kTau * 50 * double(i) / sr) + 0.5 * std::sin(kTau * 150 * double(i) / sr)) + 0.0002f * rng.bi();
  }
  return x;
}

// movable shapes, frets above the root on that string; -1: not played
struct Shape { int string; int frets[6]; };
const std::vector<Shape> shapes[kQualities] = {
  { { 0, { 0, 2, 2, 1, 0, 0 } }, { 1, { -1, 0, 2, 2, 2, 0 } } },       // major
  { { 0, { 0, 2, 2, 0, 0, 0 } }, { 1, { -1, 0, 2, 2, 1, 0 } } },       // minor
  { { 0, { 0, 2, 2, -1, -1, -1 } }, { 1, { -1, 0, 2, 2, -1, -1 } } },  // 5
  { { 0, { 0, 2, 0, 1, 0, 0 } }, { 1, { -1, 0, 2, 0, 2, 0 } } },       // 7
  { { 0, { 0, 2, 0, 0, 0, 0 } }, { 1, { -1, 0, 2, 0, 1, 0 } } },       // m7
  { { 0, { 0, -1, 1, 1, 0, -1 } }, { 1, { -1, 0, 2, 1, 2, 0 } } },     // maj7
  { { 1, { -1, 0, 2, 2, 0, 0 } } },                                    // sus2
  { { 0, { 0, 2, 2, 2, 0, 0 } }, { 1, { -1, 0, 2, 2, 3, 0 } } },       // sus4
  { { 1, { -1, 0, 1, 2, 1, -1 } } },                                   // dim
  { { 1, { -1, 0, 2, 4, 2, 0 } } },                                    // add9
};
std::vector<int> grip(int root, Quality q, size_t which = 0) {
  static constexpr int open[6] = { 40, 45, 50, 55, 59, 64 };
  const Shape& s = shapes[int(q)][which % shapes[int(q)].size()];
  const int fret = ((root - open[s.string]) % 12 + 12) % 12;
  std::vector<int> n;
  for (int i = 0; i < 6; i++) if (s.frets[i] >= 0) n.push_back(open[i] + fret + s.frets[i]);
  return n;
}

struct Ear {
  Listener l;
  double sr, t = 0;
  std::function<void(double, const Listening&)> each;
  explicit Ear(double rate = 48000) : sr(rate) { l.prepare(rate); }
  void hear(const std::vector<float>& x, int block = 480) {
    for (size_t at = 0; at < x.size(); at += size_t(block)) {
      const int n = int(std::min(x.size() - at, size_t(block)));
      l.process(x.data() + at, n);
      t += n / sr;
      if (each) each(t, l.state());
    }
  }
};

struct Prog { int up; Quality q; };
std::vector<float> progression(int tonic, const std::vector<Prog>& p, int bars, double bar = 2.0, double sr = 48000) {
  std::vector<Strum> part;
  for (int b = 0; b < bars; b++) {
    const Prog& c = p[size_t(b) % p.size()];
    for (int h = 0; h < 4; h++) part.push_back({ 0.1 + (b + h / 4.0) * bar, bar / 4 + 0.01, grip((tonic + c.up) % 12, c.q, size_t(c.up) % 2) });
  }
  return play(part, bars * bar + 0.2, sr);
}
const std::vector<Prog> kPop = { { 0, Quality::Maj }, { 7, Quality::Maj }, { 9, Quality::Min }, { 5, Quality::Maj } };
const std::vector<Prog> kMinor = { { 0, Quality::Min }, { 10, Quality::Maj }, { 8, Quality::Maj }, { 7, Quality::Dom7 } };
}  // namespace

TEST(listen, notes_over_the_whole_neck) {
  for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 }) {
    std::vector<Strum> part;
    std::vector<int> want;
    for (int i = 0; i < 47; i++) { want.push_back(40 + (i * 29) % 47); part.push_back({ 0.2 + 0.5 * i, 0.49, { want.back() } }); }     // E2 to D6, leaping
    Ear ear(sr);
    int right = 0, wrong = 0;
    std::vector<double> late(47, -1);
    ear.each = [&](double t, const Listening& s) {
      const int i = int((t - 0.2) / 0.5);
      if (t < 0.2 || i >= 47) return;
      const double in = t - 0.2 - 0.5 * i;
      const bool ok = s.now.kind == Heard::Kind::Note && s.now.note == want[size_t(i)];
      if (ok && late[size_t(i)] < 0) late[size_t(i)] = in;
      if (in > 0.2) (ok ? right : wrong)++;
    };
    ear.hear(play(part, 24, sr));
    std::sort(late.begin(), late.end());
    std::printf("    %6.0f Hz: right %.1f %%, first after %.0f ms (median), %.0f ms (9 of 10)\n", sr, 100.0 * right / (right + wrong), 1000 * late[23], 1000 * late[42]);
    CHECK_MSG(right > 0.95 * (right + wrong), "%d of %d", right, right + wrong);
    CHECK(late[23] > 0 && late[23] < 0.12);
  }
}

TEST(listen, every_chord_type_in_every_key) {
  int all = 0, good = 0, wrong = 0;
  std::vector<double> late;
  for (int q = 0; q < kQualities; q++) {
    std::vector<Strum> part;
    std::vector<int> roots;
    for (size_t v = 0; v < shapes[q].size(); v++)
      for (int i = 0; i < 12; i++) { roots.push_back((i * 5) % 12); part.push_back({ 0.2 + 1.2 * double(roots.size() - 1), 1.19, grip(roots.back(), Quality(q), v) }); }
    Ear ear;
    int n = 0, ok = 0, bad = 0;
    size_t seen = size_t(-1);
    ear.each = [&](double t, const Listening& s) {
      const size_t i = size_t(std::max(0.0, (t - 0.2) / 1.2));
      if (t < 0.2 || i >= roots.size()) return;
      const double in = t - 0.2 - 1.2 * double(i);
      const Heard& h = s.now;
      const bool same = h.kind == Heard::Kind::Chord && h.root == roots[i] && int(h.quality) == q;
      if (same && seen != i && in > 0.08) { seen = i; late.push_back(in); }
      if (in < 0.3) return;
      n++; ok += same;
      // a plainer or richer name on the same root is not wrong
      bad += h.kind == Heard::Kind::Chord && !same && !(h.root == roots[i] && ((toneMask(h.quality) & toneMask(Quality(q))) == toneMask(h.quality) || (toneMask(h.quality) & toneMask(Quality(q))) == toneMask(Quality(q))));
    };
    ear.hear(play(part, 0.4 + 1.2 * double(roots.size())));
    std::printf("    %-5s right %5.1f %%  wrong %4.1f %%\n", *suffix(Quality(q)) ? suffix(Quality(q)) : "major", 100.0 * ok / n, 100.0 * bad / n);
    CHECK_MSG(ok > 0.5 * n, "type %d", q);
    all += n; good += ok; wrong += bad;
  }
  std::sort(late.begin(), late.end());
  std::printf("    all   right %5.1f %%  wrong %4.1f %%, first after %.0f ms (median)\n", 100.0 * good / all, 100.0 * wrong / all, 1000 * late[late.size() / 2]);
  CHECK(good > 0.8 * all);
  CHECK(wrong < 0.08 * all);
  CHECK(late[late.size() / 2] < 0.3);
}

TEST(listen, detuned_guitar) {
  for (double cents : { -35.0, 35.0 }) {
    Ear ear;
    std::vector<Strum> part;
    for (int i = 0; i < 8; i++) part.push_back({ 0.1 + i, 0.99, grip(i % 2 ? 9 : 4, Quality::Min) });
    int ok = 0, n = 0;
    ear.each = [&](double t, const Listening& s) {
      const double in = std::fmod(t - 0.1, 1.0);
      if (t < 2.1 || t > 8 || in < 0.3) return;
      n++;
      ok += s.now.kind == Heard::Kind::Chord && s.now.root == (int(t - 0.1) % 2 ? 9 : 4);
    };
    ear.hear(play(part, 8.2, 48000, cents));
    CHECK_MSG(ok > 0.9 * n, "%g cents: %d of %d", cents, ok, n);
    CHECK_NEAR(ear.l.state().tuning, cents, 12);
  }
}

TEST(listen, silence_hum_and_hiss_say_nothing) {
  const auto quiet = [](const std::vector<float>& x) {
    Ear ear;
    int said = 0;
    ear.each = [&](double, const Listening& s) { said += s.now.kind != Heard::Kind::Nothing; };
    ear.hear(x);
    return said == 0 && !ear.l.state().key.known() && ear.l.state().recent.empty();
  };
  CHECK(quiet(std::vector<float>(48000 * 4, 0.0f)));
  CHECK(quiet(play({}, 6)));                                        // hum and hiss
  CHECK(quiet(whiteNoise(6, 48000, 0.05f)));
}

TEST(listen, a_chord_keeps_its_name_while_it_rings_out) {
  for (int q : { int(Quality::Maj), int(Quality::Min7), int(Quality::Add9) }) {
    Ear ear;
    int changes = 0;
    Heard last;
    ear.each = [&](double t, const Listening& s) {
      if (t > 0.6 && !s.now.same(last)) changes++;
      last = s.now;
    };
    ear.hear(play({ { 0.1, 6, grip(7, Quality(q), 1) } }, 6.2));
    CHECK_MSG(changes <= 1, "%s: %d changes", suffix(Quality(q)), changes);
    CHECK(last.kind == Heard::Kind::Chord && last.root == 7);
  }
}

TEST(listen, block_size_does_not_matter) {
  const std::vector<float> x = progression(4, kMinor, 5);
  Ear a, b;
  a.hear(x, 64);
  b.hear(x, 1000);
  CHECK(a.l.state().recent.size() == b.l.state().recent.size());
  CHECK(a.l.state().time == b.l.state().time && a.l.state().key == b.l.state().key && a.l.state().confidence == b.l.state().confidence);
}

TEST(listen, key_from_progressions_in_every_key) {
  int right = 0, shown = 0;
  std::vector<double> when;
  for (int t = 0; t < 12; t++)
    for (int m = 0; m < 2; m++) {
      Ear ear;
      double at = -1;
      ear.each = [&](double now, const Listening& s) {
        if (now < 4) CHECK(!s.key.known());                         // two chords are not a key
        if (at < 0 && s.key.known()) at = now;
      };
      ear.hear(progression(t, m ? kMinor : kPop, 14));
      const Listening& s = ear.l.state();
      shown += s.key.known();
      right += s.key == Key{ t, m == 1 };
      if (at > 0) when.push_back(at);
      if (!(s.key == Key{ t, m == 1 })) std::printf("    %s heard as %s (%.2f), then %s\n", keyName({ t, m == 1 }).c_str(), keyName(s.key).c_str(), double(s.confidence), keyName(s.second).c_str());
    }
  std::sort(when.begin(), when.end());
  std::printf("    right %d, shown %d of 24, after %.0f s (median)\n", right, shown, when[when.size() / 2]);
  CHECK(right >= 21);
  CHECK(when[when.size() / 2] < 16);
}

TEST(listen, a_melody_gives_a_key_too) {
  std::vector<Strum> part;                                          // D major, resting on D
  const int tune[] = { 62, 64, 66, 69, 66, 64, 62, 0, 67, 69, 71, 69, 66, 64, 62, 0, 62, 66, 69, 74, 73, 71, 69, 0, 67, 66, 64, 61, 62, 0, 62, 0 };
  double t = 0.1;
  for (int k = 0; k < 64; k++, t += 0.35) if (const int n = tune[k % 32]) part.push_back({ t, tune[(k + 1) % 32] ? 0.34 : 0.69, { n } });
  Ear ear;
  ear.hear(play(part, t + 0.2));
  CHECK_MSG((ear.l.state().key == Key{ 2, false }), "%s", keyName(ear.l.state().key).c_str());
}

TEST(listen, a_rest_is_not_part_of_a_note) {
  Ear ear;
  ear.hear(play({ { 0.1, 0.4, { 64 } }, { 2.5, 0.4, { 64 } } }, 3.5));
  const auto& r = ear.l.state().recent;
  CHECK_MSG(r.size() == 2, "%d events", int(r.size()));
  for (const auto& e : r) CHECK_MSG(e.length < 0.8, "%.2f s", e.length);
  Ear stabs;                                                        // a chord played in stabs stays one chord
  stabs.hear(play({ { 0.1, 0.5, grip(9, Quality::Min) }, { 1.6, 0.5, grip(9, Quality::Min) } }, 2.5));
  CHECK_MSG(stabs.l.state().recent.size() == 1, "%d events", int(stabs.l.state().recent.size()));
}

TEST(listen, evidence_fades_with_playing_not_with_time) {
  Ear ear;
  ear.hear(progression(7, kPop, 12));
  const Listening before = ear.l.state();
  CHECK((before.key == Key{ 7, false }));
  ear.hear(play({}, 60));                                           // put the guitar down for a minute
  CHECK((ear.l.state().key == before.key));
  CHECK_NEAR(ear.l.state().confidence, before.confidence, 0.1);
  double took = -1;
  const double t0 = ear.t;
  ear.each = [&](double t, const Listening& s) { if (took < 0 && s.key == Key{ 3, false }) took = t - t0; };
  ear.hear(progression(3, kPop, 25));                               // another song
  std::printf("    the new key took %.0f s\n", took);
  CHECK(took > 0 && took < 45);
  ear.l.clear();
  CHECK(!ear.l.state().key.known() && ear.l.state().recent.empty() && ear.l.state().loop.empty());
}

TEST(listen, repeated_progression) {
  Ear ear;
  ear.hear(progression(7, kPop, 11));
  const Listening& s = ear.l.state();
  CHECK_MSG(s.loop.size() == 4, "%d chords", int(s.loop.size()));
  std::string names;
  for (const Heard& h : s.loop) names += roman(h, s.key) + " ";
  CHECK_MSG(names == "I V vi IV ", "%s", names.c_str());
  CHECK(s.loops == 3);
  CHECK(s.loopAt == 2);
  Ear once;
  once.hear(progression(7, kPop, 5));
  CHECK(once.l.state().loop.empty());
}

TEST(listen, spelling_and_numerals) {
  const Key F{ 5, false }, B{ 11, false }, Ebm{ 3, true }, Fs{ 6, false }, Em{ 4, true }, D{ 2, false };
  CHECK(spell(10, F) == "Bb" && spell(10, B) == "A#" && spell(10) == "Bb");
  CHECK(spell(11, Ebm) == "Cb" && spell(5, Fs) == "E#" && spell(6, Em) == "F#");
  CHECK(spell(0, D) == "C" && spell(5, D) == "F" && spell(10, D) == "Bb");
  CHECK(keyName(Ebm) == "Eb minor" && keyName(Fs) == "F# major" && keyName({ 1, false }) == "Db major" && keyName({ 1, true }) == "C# minor" && keyName({}).empty());
  const auto chord = [](int root, Quality q, int bass = -1) { Heard h; h.kind = Heard::Kind::Chord; h.root = root; h.quality = q; h.bass = bass; return h; };
  CHECK(chordName(chord(6, Quality::Min7), D) == "F#m7" && chordName(chord(2, Quality::Maj, 6), D) == "D/F#");
  CHECK(roman(chord(0, Quality::Maj), D) == "bVII" && roman(chord(11, Quality::Min), D) == "vi" && roman(chord(9, Quality::Dom7), D) == "V7");
  CHECK(roman(chord(4, Quality::Five), Em) == "i" && roman(chord(7, Quality::Five), Em) == "bIII" && roman(chord(2, Quality::Five), D) == "I");
  for (int t = 0; t < 12; t++)                                      // every scale uses seven different letters
    for (int m = 0; m < 2; m++) {
      const Key k{ t, m == 1 };
      std::string letters;
      for (int i = 0; i < 12; i++) if (k.scale() >> i & 1) letters += spell(i, k)[0];
      std::sort(letters.begin(), letters.end());
      CHECK_MSG(letters == "ABCDEFG", "%s: %s", keyName(k).c_str(), letters.c_str());
      CHECK(chordsIn(k).size() == 7);
    }
}

TEST(listen, tap_costs_nothing_until_somebody_listens) {
  Engine e;
  e.prepare(48000);
  e.set("in.gain", 6);
  const Audio in = phrase("riff", 48000, 0.5);
  render(e, in);
  std::vector<float> got(48000);
  CHECK(e.listenTap().waiting() == 0 && e.listenTap().pull(got.data(), 48000) == 0);
  e.reset();
  e.listenTap().listen(true);
  render(e, in);
  const int n = e.listenTap().pull(got.data(), 48000);
  CHECK(n >= in.frames());
  // what arrives is the guitar after the input trim, and nothing of the effects
  double err = 0;
  for (int i = 12000; i < in.frames(); i++) err = std::max(err, std::abs(double(got[size_t(i)]) - double(in.l[size_t(i)]) * std::pow(10.0, 6 / 20.0)));
  CHECK_MSG(err < 1e-3, "%g", err);
  // a reader that slept: skips to the newest, never blocks the writer
  std::vector<float> ramp(200000);
  for (size_t i = 0; i < ramp.size(); i++) ramp[i] = float(i);
  for (size_t i = 0; i < ramp.size(); i += 100) e.listenTap().push(ramp.data() + i, 100);
  int k = 0;
  for (int m; (m = e.listenTap().pull(got.data(), 4800)) > 0;) k = m;
  CHECK(k > 0 && got[size_t(k - 1)] == ramp.back());
}

TEST(listen, anything_may_come_in) {
  Rng rng(77);
  std::vector<float> x;
  const auto dice = [&](int n) { return int((rng.bi() * 0.5f + 0.5f) * float(n) * 0.9999f); };
  while (x.size() < 48000 * 90) {
    const int kind = dice(7), n = 1000 + dice(20000);
    std::vector<float> y(static_cast<size_t>(n), 0.0f);
    if (kind < 4) {                                                 // blips, notes and clusters, cut off anywhere
      for (int k = 0; k <= kind * 2; k++) {
        const std::vector<float> p = pluck(80.0 * std::pow(2.0, dice(48) / 12.0), n / 48000.0, 48000, 0.7f, 0.6f, 0, unsigned(dice(9999)));
        for (size_t i = 0; i < y.size() && i < p.size(); i++) y[i] += 0.2f * p[i];
      }
    } else if (kind == 4) y = whiteNoise(n / 48000.0, 48000, 0.5f, unsigned(dice(99)));
    else if (kind == 5) { y[y.size() / 2] = std::nanf(""); y[y.size() / 3] = 1e9f; y[y.size() / 4] = 1; }
    x.insert(x.end(), y.begin(), y.end());
  }
  Ear ear;
  bool sane = true;
  ear.each = [&](double, const Listening& s) {
    sane = sane && std::isfinite(s.confidence) && s.confidence >= 0 && s.confidence <= 1 && s.gathered >= 0 && s.gathered <= 1 && s.loopAt < int(s.loop.size());
    for (float v : s.notes) sane = sane && v >= 0 && v <= 1;
    for (size_t i = 1; i < s.recent.size(); i++) sane = sane && s.recent[i].at >= s.recent[i - 1].at && s.recent[i].length > 0;
  };
  ear.hear(x);
  CHECK(sane);
  // the first thing ever heard is a slip, too short to keep, on the way to a chord
  for (int ms = 160; ms < 440; ms += 8) {
    Ear fresh;
    fresh.hear(play({ { 0.1, ms / 1000.0, grip(2, Quality::Maj) }, { 0.1 + ms / 1000.0, 0.8, grip(4, Quality::Maj) } }, 1.3));
    CHECK(!fresh.l.state().recent.empty() && fresh.l.state().recent.back().what.root == 4);
  }
}

TEST(listen, cost) {
  const std::vector<float> x = progression(2, kPop, 10);
  Listener l;
  l.prepare(48000);
  const auto t0 = std::chrono::steady_clock::now();
  l.process(x.data(), int(x.size()));
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("    %.2f %% of a core\n", 100 * s / (double(x.size()) / 48000));
  CHECK(s < 0.1 * double(x.size()) / 48000);
}
