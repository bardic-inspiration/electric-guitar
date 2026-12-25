#include "key.h"
#include <algorithm>
#include <cmath>

namespace gx {

namespace {
int wrap(int n) { return ((n % 12) + 12) % 12; }

// Scale degrees in rock melodies and harmony (Temperley and de Clercq, 2013), tonic first.
constexpr double kMelody[2][12] = {
  { 0.223, 0.001, 0.158, 0.015, 0.194, 0.071, 0.002, 0.169, 0.003, 0.119, 0.008, 0.035 },
  { 0.317, 0.001, 0.090, 0.159, 0.046, 0.097, 0.007, 0.131, 0.009, 0.047, 0.087, 0.009 },
};
constexpr double kHarmony[2][12] = {
  { 0.231, 0.002, 0.091, 0.004, 0.149, 0.111, 0.004, 0.193, 0.004, 0.126, 0.011, 0.076 },
  { 0.202, 0.006, 0.102, 0.127, 0.047, 0.113, 0.005, 0.177, 0.046, 0.051, 0.090, 0.034 },
};
// How often a chord stands on each degree: that corpus' root counts, split by hand into major and
// minor chords and into major and minor keys.
constexpr double kMajorOn[2][12] = {
  { 0.30, 0.004, 0.02, 0.02, 0.01, 0.21, 0.003, 0.17, 0.02, 0.01, 0.06, 0.004 },
  { 0.02, 0.010, 0.01, 0.11, 0.004, 0.05, 0.004, 0.06, 0.12, 0.005, 0.14, 0.004 },
};
constexpr double kMinorOn[2][12] = {
  { 0.012, 0.002, 0.05, 0.002, 0.04, 0.012, 0.003, 0.014, 0.002, 0.10, 0.003, 0.004 },
  { 0.33, 0.002, 0.015, 0.003, 0.003, 0.10, 0.003, 0.05, 0.003, 0.004, 0.008, 0.002 },
};

struct Spelling { const char* letters; };
constexpr int kNatural[7] = { 0, 2, 4, 5, 7, 9, 11 };       // C D E F G A B
constexpr const char* kTonics[2][12] = {
  { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" },
  { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" },
};
int letterOf(char c) { return c >= 'C' ? c - 'C' : c - 'A' + 5; }
int family(Quality q) {
  switch (q) {
    case Quality::Min: case Quality::Min7: return 1;
    case Quality::Five: case Quality::Sus2: case Quality::Sus4: return 2;
    case Quality::Dim: return 3;
    default: return 0;
  }
}
}  // namespace

unsigned Key::scale() const {
  if (!known()) return 0;
  const unsigned m = minor ? 0b010110101101u : 0b101010110101u;
  return ((m << tonic) | (m >> (12 - tonic))) & 0xFFFu;
}

std::string spell(int pitchClass, const Key& key) {
  static const char* const plain[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
  const int pc = wrap(pitchClass);
  if (!key.known()) return plain[pc];
  // the letter follows from the scale degree, the accidental from the letter
  static constexpr int degree[2][12] = { { 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 }, { 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6 } };
  const int up = wrap(pc - key.tonic), letter = (letterOf(kTonics[key.minor][key.tonic][0]) + degree[key.minor][up]) % 7;
  int acc = wrap(pc - kNatural[letter]);
  if (acc > 6) acc -= 12;
  const bool inKey = key.scale() >> pc & 1;
  const bool white = std::find(std::begin(kNatural), std::end(kNatural), pc) != std::end(kNatural);
  if (std::abs(acc) > 1 || (!inKey && white)) return plain[pc];      // no double accidentals, no Fb for a passing E
  return std::string(1, "CDEFGAB"[letter]) + (acc > 0 ? "#" : acc < 0 ? "b" : "");
}

std::string keyName(const Key& key) { return key.known() ? std::string(kTonics[key.minor][key.tonic]) + (key.minor ? " minor" : " major") : std::string(); }

std::string chordName(const Heard& h, const Key& key) {
  if (h.kind != Heard::Kind::Chord) return {};
  return spell(h.root, key) + suffix(h.quality) + (h.bass >= 0 ? "/" + spell(h.bass, key) : std::string());
}

std::string roman(const Heard& h, const Key& key) {
  static const char* const upper[12] = { "I", "bII", "II", "bIII", "III", "IV", "#IV", "V", "bVI", "VI", "bVII", "VII" };
  static const char* const lower[12] = { "i", "bii", "ii", "biii", "iii", "iv", "#iv", "v", "bvi", "vi", "bvii", "vii" };
  if (h.kind != Heard::Kind::Chord || !key.known()) return {};
  const int d = wrap(h.root - key.tonic);
  // a bare fifth or a suspended chord takes its case from the scale
  const int f = family(h.quality);
  const bool small = f == 1 || f == 3 || (f == 2 && (key.scale() >> wrap(h.root + 3) & 1) && !(key.scale() >> wrap(h.root + 4) & 1));
  std::string s = small ? lower[d] : upper[d];
  switch (h.quality) {
    case Quality::Dom7: case Quality::Min7: s += "7"; break;
    case Quality::Maj7: s += "maj7"; break;
    case Quality::Dim: s += "\xc2\xb0"; break;
    default: break;                     // colour, not function
  }
  return s;
}

void KeyFinder::reset() { *this = KeyFinder(); }

void KeyFinder::hear(const Heard& h, double seconds) {
  if (h.kind == Heard::Kind::Nothing) return;
  if (h.same(last_)) held_ += seconds; else { last_ = h; held_ = 0; }
  const double keep = std::exp(-seconds / kMemory), w = seconds * std::exp(-held_ / 1.5) * (h.kind == Heard::Kind::Pair ? 0.6 : 1.0);
  for (double& v : notes_) v *= keep;
  for (double& v : tones_) v *= keep;
  for (auto& q : chords_) for (double& v : q) v *= keep;
  for (double& v : home_) v *= keep;
  if (h.kind == Heard::Kind::Chord) {
    chords_[size_t(family(h.quality))][size_t(h.root)] += w;
    const unsigned m = h.tones();
    int n = 0;
    for (int i = 0; i < 12; i++) n += m >> i & 1;
    for (int i = 0; i < 12; i++) if (m >> i & 1) tones_[size_t(i)] += w / n;
  } else {
    const unsigned m = h.tones();
    for (int i = 0; i < 12; i++) if (m >> i & 1) notes_[size_t(i)] += h.kind == Heard::Kind::Pair ? 0.5 * w : w;
  }
}

void KeyFinder::home(const Heard& c, double weight) {
  if (c.kind == Heard::Kind::Nothing) return;
  const bool chord = c.kind == Heard::Kind::Chord;
  const int root = chord ? c.root : wrap(c.note), f = chord ? family(c.quality) : 2;
  const auto add = [&](int minor) { double& v = home_[size_t(root * 2 + minor)]; v += weight * std::max(0.0, 1 - v / 5); };    // repeats convince less and less
  if (f != 1 && f != 3) add(0);
  if (f == 1 || f == 2) add(1);
}

void KeyFinder::decide(double seconds) {
  std::array<double, 24> s{};
  double mass = 0;
  int distinct = 0;
  for (int i = 0; i < 12; i++) {
    double q = notes_[size_t(i)] + 3 * tones_[size_t(i)];
    for (const auto& c : chords_) mass += c[size_t(i)];
    mass += notes_[size_t(i)];
    distinct += q > 0.35;
  }
  for (int t = 0; t < 12; t++)
    for (int m = 0; m < 2; m++) {
      double v = home_[size_t(t * 2 + m)];
      for (int i = 0; i < 12; i++) {
        const int pc = (t + i) % 12;
        v += notes_[size_t(pc)] * std::log(kMelody[m][i] * 0.94 + 0.005) + 1.5 * tones_[size_t(pc)] * std::log(kHarmony[m][i] * 0.94 + 0.005);
        const double a = kMajorOn[m][i] * 0.94 + 0.005, b = kMinorOn[m][i] * 0.94 + 0.005;
        v += 0.7 * (chords_[0][size_t(pc)] * std::log(a) + chords_[1][size_t(pc)] * std::log(b) + chords_[2][size_t(pc)] * std::log(a + b) + chords_[3][size_t(pc)] * std::log(i == 11 || (m && i == 2) ? 0.02 : 0.005));
      }
      s[size_t(t * 2 + m)] = 0.5 * v;
    }
  const double top = *std::max_element(s.begin(), s.end());
  double sum = 0;
  for (double& v : s) { v = std::exp(v - top); sum += v; }
  for (double& v : s) v /= sum;

  gathered_ = float(std::min({ 1.0, mass / 4.5, distinct / 5.0 }));
  if (gathered_ < 1 && !key_.known()) { p1_ = p2_ = 0; return; }
  int best = int(std::max_element(s.begin(), s.end()) - s.begin());
  if (!key_.known()) {
    // One key must stand out, or one scale: a major key and its relative minor share theirs.
    const size_t kin = size_t(best % 2 ? wrap(best / 2 + 3) * 2 : wrap(best / 2 + 9) * 2 + 1);
    if (s[size_t(best)] < 0.55 && s[size_t(best)] + s[kin] < 0.75) return;
    key_ = { best / 2, best % 2 == 1 };
    rival_ = 0;
  } else if (best != key_.index()) {                               // change only for something clearly better, for a while
    rival_ = s[size_t(best)] > s[size_t(key_.index())] + 0.15 ? rival_ + seconds : 0;
    if (rival_ > 2) { key_ = { best / 2, best % 2 == 1 }; rival_ = 0; }
  } else rival_ = 0;
  const int k = key_.index();
  p1_ = float(s[size_t(k)]);
  int second = -1;
  for (int i = 0; i < 24; i++) if (i != k && (second < 0 || s[size_t(i)] > s[size_t(second)])) second = i;
  second_ = { second / 2, second % 2 == 1 };
  p2_ = float(s[size_t(second)]);
}

}  // namespace gx
