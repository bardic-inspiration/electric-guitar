// The listening feature without its page: signal in, what was heard out. Keeps a short memory of
// notes and chords, the key they suggest, and the progression if one repeats.
// Runs on a thread of the caller's, fed from a ListenTap; costs about 1 % of a core.
#pragma once
#include <array>
#include <deque>
#include <utility>
#include <vector>
#include "key.h"

namespace gx {

bool alike(const Heard& a, const Heard& b);          // the same chord as far as a progression goes: C, C7 and Cadd9 are, C and Cm are not

struct Event {
  Heard what;
  double at = 0;                // seconds of listening
  double length = 0;
  uint32_t id = 0;              // stays the same while the event grows
};

// Everything the page shows.
struct Listening {
  Heard now;                    // the last thing heard
  bool ringing = false;         // it still sounds
  float level = -120;           // dB
  float tuning = 0;             // cents, the whole guitar
  double time = 0;              // seconds of listening
  std::vector<Event> recent;    // oldest first
  std::array<float, 12> notes{}, majors{}, minors{};   // 0..1: how recently and how much each was played
  Key key, second;
  float confidence = 0, secondConfidence = 0, gathered = 0;
  std::vector<Heard> loop;      // the repeated progression, from where it began
  int loops = 0;                // times through, counting the one under way
  int loopAt = -1;              // the chord being played now, or -1 off the track
};

class Listener {
 public:
  void prepare(double sampleRate);
  void clear();                                    // forget everything heard so far
  void process(const float* x, int n);
  const Listening& state() const { return s_; }
  const KeyFinder& keys() const { return keys_; }
  double sampleRate() const { return sr_; }

 private:
  struct Memory : Event { std::vector<std::pair<Heard, double>> names; };   // what one chord was heard as
  void frame(const NoteFrame& f);
  void remember();
  void findLoop();

  double sr_ = 0, dt_ = 0.02;
  NoteFinder notes_;
  ChordFinder chords_;
  KeyFinder keys_;
  std::deque<Memory> events_;
  uint32_t nextId_ = 1;
  double quiet_ = 10;           // seconds since anything sounded
  double unnamed_ = 0;          // seconds of sound without a name
  double usual_ = 0.3;          // length of a melody's notes
  bool first_ = true;           // nothing kept yet since the last long pause
  int stale_ = 0;               // chords since the loop last fitted
  Listening s_;
};

}  // namespace gx
