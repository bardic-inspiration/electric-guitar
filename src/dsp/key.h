// The key: which of the 24 the recent playing fits, and the words that follow from it (note
// spelling, roman numerals). Evidence is what was heard and for how long; it fades with playing
// time, so a pause costs nothing and a new song takes over within half a minute.
#pragma once
#include <array>
#include <string>
#include <vector>
#include "chords.h"

namespace gx {

struct Key {
  int tonic = -1;                       // 0..11, C = 0
  bool minor = false;
  bool known() const { return tonic >= 0; }
  bool operator==(const Key&) const = default;
  unsigned scale() const;               // pitch classes, as bits
  int index() const { return tonic * 2 + (minor ? 1 : 0); }
};

// Spelling: "Bb" in F, "A#" in B. Without a key, the names guitarists use most.
std::string spell(int pitchClass, const Key& key = {});
std::string keyName(const Key& key);                                 // "E minor"
std::string chordName(const Heard& chord, const Key& key = {});      // "F#m7", "D/F#"
std::string roman(const Heard& chord, const Key& key);               // "bVII", "vi", "V7"
std::vector<Heard> chordsIn(const Key& key);                         // the seven a rock song in this key draws on

class KeyFinder {
 public:
  static constexpr double kMemory = 40;            // seconds of playing for evidence to fade to a third
  void reset();
  // `seconds` more of this. Long-held sounds count less and less.
  // present: probability per pitch class, used where no name was found.
  void hear(const Heard& h, const std::array<float, 12>& present, double seconds);
  // A cue that this chord is home: it began the playing, or a repeated progression.
  void home(const Heard& chord, double weight);
  void decide(double seconds);                     // once per frame after hear()

  Key key() const { return key_; }                 // unknown until there is enough
  Key second() const { return second_; }           // the next best
  float confidence() const { return p1_; }         // probability of key()
  float secondConfidence() const { return p2_; }
  float gathered() const { return gathered_; }     // 0..1: how much of the needed evidence there is
  const std::array<double, 24>& odds() const { return odds_; }     // of every key, by Key::index(), decided or not

 private:
  double held_ = 0;
  Heard last_;
  std::array<double, 12> notes_{}, tones_{};       // from single notes; from chords
  std::array<std::array<double, 12>, 4> chords_{}; // major, minor, fifths, diminished
  std::array<double, 24> home_{}, odds_{};
  Key key_, second_;
  float p1_ = 0, p2_ = 0, gathered_ = 0;
  double rival_ = 0;                               // how long another key has been ahead
};

}  // namespace gx
