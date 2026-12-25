#include "chords.h"
#include <algorithm>
#include <cmath>
#include "core/math.h"

namespace gx {

namespace {
struct Type { const char* suffix; unsigned mask; float prior; };
constexpr unsigned bits(std::initializer_list<int> v) { unsigned m = 0; for (int i : v) m |= 1u << i; return m; }
const Type kTypes[kQualities] = {
  { "", bits({ 0, 4, 7 }), 0.0f },          { "m", bits({ 0, 3, 7 }), 0.0f },        { "5", bits({ 0, 7 }), -0.3f },
  { "7", bits({ 0, 4, 7, 10 }), -0.5f },    { "m7", bits({ 0, 3, 7, 10 }), -0.5f },  { "maj7", bits({ 0, 4, 7, 11 }), -0.7f },
  { "sus2", bits({ 0, 2, 7 }), -0.8f },     { "sus4", bits({ 0, 5, 7 }), -0.8f },    { "dim", bits({ 0, 3, 6 }), -1.0f },
  { "add9", bits({ 0, 2, 4, 7 }), -0.8f },
};
constexpr int kNone = 12 * kQualities;
int pc(int n) { return ((n % 12) + 12) % 12; }
unsigned turn(unsigned mask, int by) { return ((mask << by) | (mask >> (12 - by))) & 0xFFFu; }
}  // namespace

const char* suffix(Quality q) { return kTypes[int(q)].suffix; }
unsigned toneMask(Quality q) { return kTypes[int(q)].mask; }

unsigned Heard::tones() const {
  if (kind == Kind::Note) return 1u << pc(note);
  if (kind == Kind::Pair) return 1u << pc(note) | 1u << pc(second);
  if (kind == Kind::Chord) return turn(toneMask(quality), root);
  return 0;
}

void ChordFinder::prepare(double frameRate) { rate_ = frameRate; reset(); }

void ChordFinder::reset() {
  now_ = next_ = {};
  nextFor_ = unsure_ = heldFor_ = 0; sinceOnset_ = 1000; low_ = 0;
  fading_ = true;
  present_.fill(0); bass_.fill(0);
  belief_.fill(1.0f / kStates);
}

const Heard& ChordFinder::update(const NoteFrame& f) {
  constexpr int kN = NoteFrame::kCount;
  low_ = std::min(low_, f.level);
  if (f.onset || f.level > low_ + 3) { sinceOnset_ = 0; low_ = f.level; }      // struck, or swelling
  else sinceOnset_++;
  if (!f.sounding) {
    fading_ = true;
    present_.fill(0); bass_.fill(0);
    belief_.fill(1.0f / kStates);
    nextFor_ = 0;
    return now_;
  }

  // Strengths, less what a lower note's overtones could account for.
  std::array<float, size_t(kN)> s = f.strength;
  static constexpr struct { int up; float part; } kOver[] = { { 19, 0.45f }, { 28, 0.8f }, { 31, 0.3f }, { 34, 0.3f }, { 38, 0.25f }, { 40, 0.3f } };
  for (const auto& o : kOver)
    for (int n = o.up; n < kN; n++) s[size_t(n)] -= o.part * f.strength[size_t(n - o.up)];
  std::array<float, 12> chroma{};
  int lowest = -1;
  for (int n = 0; n < kN; n++) {
    const int midi = NoteFrame::kLow + n;
    const float v = midi > 76 ? 0.5f * s[size_t(n)] : s[size_t(n)];
    chroma[size_t(pc(midi))] = std::max(chroma[size_t(pc(midi))], v);
    if (lowest < 0 && midi >= 38 && v > 0.22f) lowest = midi;
  }
  int count = 0;
  unsigned have = 0;
  for (int p = 0; p < 12; p++) {
    present_[size_t(p)] = clamp(1.0f / (1.0f + std::exp(-(chroma[size_t(p)] - 0.17f) / 0.035f)), 0.03f, 0.97f);
    if (present_[size_t(p)] > 0.5f) { count++; have |= 1u << p; }
  }

  // The filter. After a change of notes the past says little; while they ring it says a lot.
  const bool fresh = f.age < 0.15f;
  const float leak = fresh ? 0.2f : 0.004f;
  float sum = 0;
  for (float b : belief_) sum += b;
  std::array<float, kStates> ll;
  std::array<float, 12> yes, no;
  float allNo = 0;
  for (size_t p = 0; p < 12; p++) { yes[p] = std::log(present_[p]); no[p] = std::log(1 - present_[p]); allNo += no[p]; }
  for (int r = 0; r < 12; r++)
    for (int q = 0; q < kQualities; q++) {
      const unsigned m = kTypes[q].mask;
      float v = kTypes[q].prior + allNo;
      for (int i = 0; i < 12; i++) {
        if (!(m >> i & 1)) continue;
        const size_t p = size_t((r + i) % 12);
        // the fifth is often left out, and says little; in a power chord it is half of the evidence
        v += (i == 7 && q != int(Quality::Five) ? std::max(yes[p], -1.2f) : yes[p]) - no[p];
      }
      if (lowest >= 0) { const int b = (pc(lowest) - r + 12) % 12; v += b == 0 ? 0.0f : (m >> b & 1) ? -1.5f : -3.0f; }
      ll[size_t(r * kQualities + q)] = v;
    }
  ll[size_t(kNone)] = -4.5f;
  const float top = *std::max_element(ll.begin(), ll.end());
  float total = 0;
  for (size_t i = 0; i < size_t(kStates); i++) {
    belief_[i] = ((1 - leak) * belief_[i] / sum + leak / kStates) * std::exp(0.35f * (ll[i] - top)) + 1e-12f;
    total += belief_[i];
  }
  for (float& b : belief_) b /= total;
  for (int p = 0; p < 12; p++) bass_[size_t(p)] += 0.12f * ((lowest >= 0 && pc(lowest) == p ? 1.0f : 0.0f) - bass_[size_t(p)]);

  // What this frame says.
  Heard h;
  if (f.single >= 0) {
    h.kind = Heard::Kind::Note;
    h.note = f.single;
    h.confidence = 1;
  } else if (count >= 2) {
    const int best = int(std::max_element(belief_.begin(), belief_.end()) - belief_.begin());
    const float b = belief_[size_t(best)];
    if (best != kNone && b > 0.6f && f.age > 0.08f) {
      h.kind = Heard::Kind::Chord;
      h.root = best / kQualities;
      h.quality = Quality(best % kQualities);
      h.confidence = b;
    } else if (count == 2 && f.age > 0.15f) {
      int lo = -1, hi = -1;
      for (int n = 0; n < kN; n++) {
        const int midi = NoteFrame::kLow + n;
        if (!(have >> pc(midi) & 1) || s[size_t(n)] < 0.2f) continue;
        if (lo < 0) lo = midi;
        else if (hi < 0 && pc(midi) != pc(lo)) hi = midi;
      }
      if (hi - lo > 2) { h.kind = Heard::Kind::Pair; h.note = lo; h.second = hi; h.confidence = 0.5f; }     // closer: a melody's notes overlapping
    }
  }

  heldFor_++;

  // Hysteresis. A sound that only loses notes as it rings out keeps its name.
  if (h.kind != Heard::Kind::Nothing) {
    // a note picked out of the chord that is still ringing does not end it at once
    const bool picked = h.kind == Heard::Kind::Note && now_.kind == Heard::Kind::Chord && !fading_ && heldFor_ > int(0.2 * rate_) && (h.tones() & ~now_.tones()) == 0;
    const int wait = picked ? int(0.3 * rate_) : h.kind == Heard::Kind::Pair ? 5 : 2;
    if (h.same(next_)) nextFor_++; else { next_ = h; nextFor_ = 1; }
    const bool less = !fading_ && (h.tones() & ~now_.tones()) == 0 && sinceOnset_ > int(0.35 * rate_);
    if (h.same(now_)) { fading_ = false; now_.confidence = h.confidence; }
    else if (nextFor_ >= wait && !less) { now_ = h; fading_ = false; heldFor_ = 0; }
    unsure_ = 0;
  } else {
    nextFor_ = 0;
    // no name fits, and notes sound that the last one does not have: say nothing
    unsure_ = have & ~now_.tones() ? unsure_ + 1 : 0;
    if (unsure_ > int(0.5 * rate_)) { now_ = {}; fading_ = false; }
  }
  if (now_.kind == Heard::Kind::Chord && !fading_ && heldFor_ < int(rate_)) {      // later the lowest string may have died first
    const int b = int(std::max_element(bass_.begin(), bass_.end()) - bass_.begin());
    // slow to believe: at a change the bass moves before the name does
    now_.bass = bass_[size_t(b)] > 0.9f && b != now_.root && (now_.tones() >> b & 1) ? b : bass_[size_t(b)] > 0.5f && b == now_.root ? -1 : now_.bass;
  }
  return now_;
}

}  // namespace gx
