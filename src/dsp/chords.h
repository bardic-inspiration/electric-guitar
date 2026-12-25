// From note strengths to a name: a single note, a pair of notes or a chord, or nothing when the
// evidence is thin. Each chord type is scored by which of its notes are present and which others
// are; a hidden Markov filter over all of them keeps the answer steady while a chord rings and lets
// it go at once when the notes change.
#pragma once
#include <array>
#include <string>
#include "notes.h"

namespace gx {

enum class Quality : unsigned char { Maj, Min, Five, Dom7, Min7, Maj7, Sus2, Sus4, Dim, Add9 };
inline constexpr int kQualities = 10;
const char* suffix(Quality q);                     // "", "m", "5", "7", "m7", "maj7", ...
unsigned toneMask(Quality q);                      // bit i: i semitones above the root

struct Heard {
  enum class Kind : unsigned char { Nothing, Note, Pair, Chord };
  Kind kind = Kind::Nothing;
  int note = -1;                // Note: MIDI number. Pair: the lower note
  int second = -1;              // Pair: the upper note
  int root = -1;                // Chord: 0..11, C = 0
  Quality quality = Quality::Maj;
  int bass = -1;                // Chord: 0..11 if another chord note is lowest, else -1
  float confidence = 0;         // 0..1
  unsigned tones() const;       // pitch classes, as bits
  bool same(const Heard& o) const { return kind == o.kind && note == o.note && second == o.second && root == o.root && (kind != Kind::Chord || quality == o.quality); }
};

class ChordFinder {
 public:
  void prepare(double frameRate);
  void reset();
  // One frame. The result stands until something else is heard; `fading` once the sound has gone.
  const Heard& update(const NoteFrame& f);
  bool fading() const { return fading_; }
  const std::array<float, 12>& present() const { return present_; }     // probability per pitch class

 private:
  static constexpr int kStates = 12 * kQualities + 1;    // the last: none of these
  double rate_ = 47;
  Heard now_, next_;
  int nextFor_ = 0, sinceOnset_ = 1000, unsure_ = 0, heldFor_ = 0;
  float low_ = 0;                                        // dB, the quietest since the last stroke
  bool fading_ = true;
  std::array<float, 12> present_{};
  std::array<float, kStates> belief_{};
  std::array<float, 12> bass_{};
};

}  // namespace gx
