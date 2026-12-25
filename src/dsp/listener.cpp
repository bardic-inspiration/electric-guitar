#include "listener.h"
#include <algorithm>
#include <cmath>

namespace gx {

namespace {
constexpr double kPause = 3;                 // seconds: what comes after is a new start
constexpr double kRest = 0.12;               // seconds of silence between two notes, rather than a flicker
constexpr double kForget = 150;              // seconds of listening an event is kept
constexpr size_t kMost = 96;
constexpr double kBeat = 0.45;               // seconds: a chord shorter than this is not part of a progression

enum class Side { Major, Minor, Open };
Side side(Quality q) {
  switch (q) {
    case Quality::Min: case Quality::Min7: case Quality::Dim: return Side::Minor;
    case Quality::Five: case Quality::Sus2: case Quality::Sus4: return Side::Open;
    default: return Side::Major;
  }
}
double least(const Heard& h) { return h.kind == Heard::Kind::Chord ? 0.25 : h.kind == Heard::Kind::Pair ? 0.2 : 0.06; }
}  // namespace

bool alike(const Heard& a, const Heard& b) {
  if (a.kind != Heard::Kind::Chord || b.kind != Heard::Kind::Chord || a.root != b.root) return false;
  const Side x = side(a.quality), y = side(b.quality);
  return x == y || x == Side::Open || y == Side::Open;
}

void Listener::prepare(double sampleRate) {
  sr_ = sampleRate;
  notes_.prepare(sampleRate);
  dt_ = 1.0 / notes_.frameRate();
  chords_.prepare(notes_.frameRate());
  clear();
}

void Listener::clear() {
  chords_.reset();
  keys_.reset();
  events_.clear();
  quiet_ = 10; unnamed_ = 0; usual_ = 0.3; first_ = true; stale_ = 0;
  s_ = {};
}

void Listener::process(const float* x, int n) {
  notes_.process(x, n, [this](const NoteFrame& f) { frame(f); });
}

void Listener::frame(const NoteFrame& f) {
  s_.time += dt_;
  s_.level = f.level;
  s_.tuning = notes_.tuning();
  s_.now = chords_.update(f);
  s_.ringing = !chords_.fading();
  if (!s_.ringing) {
    if (quiet_ < 1 && quiet_ + dt_ >= 1 && !events_.empty() && events_.back().length > 0.5) keys_.home(events_.back().what, 1.0);   // where it came to rest
    quiet_ += dt_;
    return;
  }

  // glow: up with playing, down with playing, and still while nothing sounds
  const auto fade = [this](std::array<float, 12>& a, double seconds) { for (float& v : a) v *= float(std::exp(-dt_ / seconds)); };
  const auto lift = [this](float& v, double seconds) { v += (1 - v) * float(1 - std::exp(-dt_ / seconds)); };
  fade(s_.notes, 3); fade(s_.majors, 14); fade(s_.minors, 14);
  const unsigned m = s_.now.tones();
  for (int i = 0; i < 12; i++) if (m >> i & 1) lift(s_.notes[size_t(i)], 0.15);
  if (s_.now.kind == Heard::Kind::Chord) {
    if (side(s_.now.quality) != Side::Minor) lift(s_.majors[size_t(s_.now.root)], 1.0);
    if (side(s_.now.quality) == Side::Minor) lift(s_.minors[size_t(s_.now.root)], 1.0);
  }

  keys_.hear(s_.now, chords_.present(), dt_);
  if (s_.now.kind != Heard::Kind::Nothing) { remember(); unnamed_ = 0; }
  else unnamed_ += dt_;
  keys_.decide(dt_);
  quiet_ = 0;

  s_.key = keys_.key(); s_.second = keys_.second();
  s_.confidence = keys_.confidence(); s_.secondConfidence = keys_.secondConfidence();
  s_.gathered = keys_.gathered();
}

void Listener::remember() {
  const Heard& h = s_.now;
  if (quiet_ > kPause) first_ = true;
  Memory* last = events_.empty() ? nullptr : &events_.back();
  // a note struck again after a rest is a new note; a chord played in stabs stays one chord of the progression
  const bool again = last && quiet_ > kRest && h.kind != Heard::Kind::Chord && last->what.kind != Heard::Kind::Chord;
  const bool near = last && quiet_ < kPause && unnamed_ < 0.6 && !again;
  const bool on = near && (h.same(last->what) || alike(h, last->what) || std::any_of(last->names.begin(), last->names.end(), [&](const auto& n) { return h.same(n.first); }));
  if (!on) {
    if (last && last->length < least(last->what)) events_.pop_back();      // a stumble on the way from one to the next
    else if (last && last->what.kind == Heard::Kind::Note) {               // melodies rest on the home note
      if (last->length > 1.7 * usual_ && last->length > 0.4) keys_.home(last->what, 0.3);
      usual_ += 0.15 * (std::min(last->length, 1.0) - usual_);
    }
    last = events_.empty() ? nullptr : &events_.back();
    if (!(last && near && (h.same(last->what) || alike(h, last->what)))) {         // else back to what was there before the stumble
      Memory e;
      e.what = h; e.at = s_.time; e.id = nextId_++;
      // the first string of a slow strum is part of its chord
      if (near && last && h.kind == Heard::Kind::Chord && last->what.kind == Heard::Kind::Note && last->length < 0.35 && (last->what.tones() & ~h.tones()) == 0) { e.at = last->at; events_.pop_back(); }
      e.names.emplace_back(h, 0.0);
      events_.push_back(std::move(e));
      while (events_.size() > kMost || events_.front().at < s_.time - kForget) events_.pop_front();
    }
    last = &events_.back();
  }
  const double before = last->length;
  last->length = s_.time - last->at + dt_;
  auto it = std::find_if(last->names.begin(), last->names.end(), [&](const auto& n) { return h.same(n.first); });
  if (it == last->names.end()) it = last->names.insert(it, { h, 0.0 });
  it->first.bass = h.bass;
  it->second += dt_;
  last->what = std::max_element(last->names.begin(), last->names.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;

  if (first_ && last->length > 0.6) { first_ = false; keys_.home(last->what, 2.0); }   // most playing starts at home
  if (h.kind == Heard::Kind::Chord && before < kBeat && last->length >= kBeat) {
    findLoop();
    if (events_.size() > 1) {                      // a seventh chord falling a fifth has come home (unless it is a blues)
      const Heard& from = events_[events_.size() - 2].what;
      if (from.kind == Heard::Kind::Chord && from.quality == Quality::Dom7 && h.quality != Quality::Dom7 && h.root == (from.root + 5) % 12) keys_.home(h, 1.5);
    }
  }
  s_.recent.assign(events_.begin(), events_.end());
}

// A progression is a run of chords that repeats the one `period` before it.
void Listener::findLoop() {
  std::vector<double> lengths;
  for (const Memory& e : events_) if (e.what.kind == Heard::Kind::Chord) lengths.push_back(e.length);
  if (lengths.size() < 4) return;
  std::nth_element(lengths.begin(), lengths.begin() + long(lengths.size() / 2), lengths.end());
  const double brief = std::max(kBeat, 0.3 * lengths[lengths.size() / 2]);
  std::vector<const Memory*> seq;
  for (const Memory& e : events_) {
    if (e.what.kind != Heard::Kind::Chord || (e.length < brief && &e != &events_.back())) continue;
    if (!seq.empty() && alike(seq.back()->what, e.what)) continue;
    seq.push_back(&e);
  }
  const int n = int(seq.size());
  for (int period = 2; period <= 8; period++) {
    int run = 0;
    while (n - 1 - run - period >= 0 && alike(seq[size_t(n - 1 - run)]->what, seq[size_t(n - 1 - run - period)]->what)) run++;
    if (run < period) continue;
    const int from = n - run - period, times = (run + period + period - 1) / period;
    double played = 0;                                // chords that turn up in a melody are not a progression
    for (int i = from; i < n; i++) played += seq[size_t(i)]->length;
    if (played < 0.6 * (s_.time - seq[size_t(from)]->at)) continue;
    if (times > s_.loops || int(s_.loop.size()) != period) keys_.home(seq[size_t(from)]->what, 2.0);
    s_.loop.clear();
    for (int i = 0; i < period; i++) {               // each chord by the name it had longest, over all rounds
      const Memory* best = seq[size_t(from + i)];
      for (int k = from + i; k < n; k += period) if (seq[size_t(k)]->length > best->length) best = seq[size_t(k)];
      s_.loop.push_back(best->what);
      s_.loop.back().bass = -1;
    }
    s_.loops = times;
    s_.loopAt = (n - 1 - from) % period;
    stale_ = 0;
    return;
  }
  s_.loopAt = -1;
  if (!s_.loop.empty() && ++stale_ > std::max(3, int(s_.loop.size()))) { s_.loop.clear(); s_.loops = 0; }
}

}  // namespace gx
