// The listening feature without its page: signal in, what was heard out. Keeps a short memory of
// notes and chords, the key they suggest, and the progression if one repeats.
//
// ListenTap is the audio thread's end: a ring it writes to only while somebody listens. Listener
// does the work on a thread of the caller's (about 1 % of a core).
#pragma once
#include <atomic>
#include <deque>
#include <memory>
#include <utility>
#include <vector>
#include "key.h"

namespace gx {

class ListenTap {
 public:
  ListenTap() : buf_(new std::atomic<float>[kSize]) { for (uint32_t i = 0; i < kSize; i++) buf_[i].store(0, std::memory_order_relaxed); }
  void listen(bool on) { on_.store(on, std::memory_order_release); }        // any thread
  // audio thread
  void push(const float* x, int n) noexcept {
    if (!on_.load(std::memory_order_relaxed)) return;
    const uint32_t w = w_.load(std::memory_order_relaxed);
    for (int i = 0; i < n; i++) buf_[(w + uint32_t(i)) % kSize].store(x[i], std::memory_order_relaxed);
    w_.store(w + uint32_t(n), std::memory_order_release);
  }
  // One reader: everything since the last call, at most `max`. After a stall the oldest is skipped.
  int pull(float* dst, int max) noexcept {
    const uint32_t w = w_.load(std::memory_order_acquire);
    if (w - r_ > kSize * 3 / 4) r_ = w - kSize / 2;
    const int n = int(std::min(w - r_, uint32_t(max)));
    for (int i = 0; i < n; i++) dst[i] = buf_[(r_ + uint32_t(i)) % kSize].load(std::memory_order_relaxed);
    r_ += uint32_t(n);
    return n;
  }
  void skip() noexcept { r_ = w_.load(std::memory_order_acquire); }

 private:
  static constexpr uint32_t kSize = 1u << 16;     // 1.4 s at 48 kHz, 0.34 s at 192 kHz
  std::unique_ptr<std::atomic<float>[]> buf_;
  std::atomic<uint32_t> w_{ 0 };
  std::atomic<bool> on_{ false };
  uint32_t r_ = 0;
};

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
  int loopAt = -1;              // the chord being played now
};

class Listener {
 public:
  void prepare(double sampleRate);
  void clear();                                    // forget everything heard so far
  void process(const float* x, int n);
  const Listening& state() const { return s_; }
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
  double usual_ = 0.3;          // length of a melody's notes
  bool first_ = true;           // nothing kept yet since the last long pause
  int stale_ = 0;               // chords since the loop last fitted
  Listening s_;
};

}  // namespace gx
