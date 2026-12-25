// 11 BAND - drums and bass to play along to. Runs after the clock (tempo) and joins the signal
// after the master volume, like the click: no guitar effect touches it, and patches do not
// contain it. The repertoire is band/patterns.*, the sounds band/drums.h and band/bass.h.
//
// Play starts the clock with its count-in, or joins on the next bar line if the clock is already
// running; the click then keeps quiet unless asked for. Stop stops both, and stopping the clock
// stops the band. A new beat, bassline, progression or key takes over on a bar line, after a fill
// if there is time for one.
//
// Timing: hits are placed on the sample from the clock's beat position, a little ahead of time so
// that a human drummer can also be early. Everything random is a hash of the position, so a song
// plays the same every time and at any block size.
// commands: 1 play / stop, 2 play, 3 stop
// meters: 0 state (0 stopped, 1 waiting for the bar line, 2 playing), 1 position in the bar in beats
//         (negative during the count-in), 2 bar of the beat + 64 x bar of the bassline, 3 beat
//         sounding, 4 bassline sounding, 5 bar of the progression, 6 tempo, 7 fill (0/1)
#include <algorithm>
#include <cmath>
#include <memory>
#include "band/bass.h"
#include "band/drums.h"
#include "band/patterns.h"
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
using namespace gx::band;
enum { kKey, kScale, kBeat, kBass, kProg, kKitP, kToneP, kDrumLevel, kBassLevel, kDrumsOn, kBassOn, kFillEvery, kClick };

template <class V> std::vector<std::string> names(const V& all) {
  std::vector<std::string> v;
  for (const auto& x : all) v.push_back(x.name);
  return v;
}

template <class V> int indexOf(const V& all, const char* name) {
  for (size_t i = 0; i < all.size(); i++) if (all[i].name == name) return int(i);
  return 0;
}

uint32_t mix(uint32_t a, uint32_t b, uint32_t c) {         // position -> seed
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (c + 0x165667B1u) * 0xC2B2AE35u;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  return h ? h : 1;
}

class Band final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "band"; m.name = "Band"; m.tag = "BD"; m.kind = Kind::Aux; m.order = 115; m.stereo = true; m.wide = 0;
      const auto level = [](float v, const float*) { return v <= -39.9f ? std::string("OFF") : formatUnit(Unit::dB, v); };
      std::vector<std::string> kits{ "AUTO" }, tones{ "AUTO" };
      for (int k = 0; k < kKits; k++) kits.push_back(kitName(k));
      for (int k = 0; k < kTones; k++) tones.push_back(toneName(k));
      m.params = {
        pOpt("key", "Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 9),
        pOpt("scale", "Scale", { "MAJOR", "MINOR" }, 1),
        pOpt("beat", "Beat", names(beats()), indexOf(beats(), "Straight Rock")),
        pOpt("bass", "Bassline", names(basses()), indexOf(basses(), "Root Eighths")),
        pOpt("prog", "Chords", names(progressions()), indexOf(progressions(), "Pop")),
        pOpt("kit", "Kit", kits, 0),
        pOpt("tone", "Tone", tones, 0),
        pLin("drumlevel", "Drums", -40, 6, 0, Unit::dB, 0.5f).f(level).l([](const float*) { return "Level"; }),
        pLin("basslevel", "Bass", -40, 6, 0, Unit::dB, 0.5f).f(level).l([](const float*) { return "Level"; }),
        pOpt("drumson", "Drums On", { "OFF", "ON" }, 1),
        pOpt("basson", "Bass On", { "OFF", "ON" }, 1),
        pOpt("fill", "Fills", { "OFF", "4 BARS", "8 BARS" }, 2),
        pOpt("click", "Click", { "OFF", "ON" }, 0),
      };
      return m;
    }();
    return i;
  }

  void prepare(const Shared& s) override {
    fs_ = s.sr; ctrl_ = s.ctrl;
    tables_ = NoiseTables::get(fs_);
    room_.prepare(fs_);
    low_.prepare(fs_);
    for (Smooth* g : { &drumG_, &bassG_ }) g->setTime(0.015, s.tickRate);
    busAtk_ = tcCoef(0.007, fs_); busRel_ = tcCoef(0.11, fs_);
    fadeOut_ = float(1 / (0.09 * fs_)); fadeIn_ = float(1 / (0.002 * fs_));
    want_ = playing_ = false; wasRolling_ = false;
    filling_ = crash_ = false;
    fills(); kitSpec(0);                                   // tables built on first use: not on the audio thread
    reset();
  }
  // Clears what sounds but keeps the place in the song: the engine also calls this to recover from
  // a bad input sample. A clock that has stopped ends the song by itself.
  void reset() override {
    hush();
    drumG_.reset(); bassG_.reset();
    kit_ = -1;
  }
  void command(int code, float) override {
    if (code == 1) press_ = press_ == 0 ? (want_ ? 3 : 2) : 0;
    else if (code == 2 || code == 3) press_ = code;
  }

  void control(const float* p, Shared& s) override {
    Transport& t = s.transport;
    const auto opt = [p](int i, int n) { return clamp(int(p[i] + 0.5f), 0, n - 1); };
    key_ = opt(kKey, 12); minor_ = opt(kScale, 2) == 1;
    beat_ = opt(kBeat, int(beats().size())); bass_ = opt(kBass, int(basses().size())); prog_ = opt(kProg, int(progressions().size()));
    kitChoice_ = opt(kKitP, kKits + 1) - 1; toneChoice_ = opt(kToneP, kTones + 1) - 1;
    drumsOn_ = p[kDrumsOn] > 0.5f && p[kDrumLevel] > -39.9f; bassOn_ = p[kBassOn] > 0.5f && p[kBassLevel] > -39.9f;
    fillEvery_ = opt(kFillEvery, 3) * 4;
    drumG_.tick(drumsOn_ ? dbToLin(p[kDrumLevel]) : 0.0f, s.ctrl);
    bassG_.tick(bassOn_ ? dbToLin(p[kBassLevel]) : 0.0f, s.ctrl);

    // the clock, counted per tick rather than read back: its own sum depends on how blocks fall
    if (t.playing && !wasRolling_) pos_ = 0;
    else if (t.playing) pos_ += inc_ * ctrl_;
    if (t.playing && std::abs(pos_ - t.phase) > 0.02 + t.inc * ctrl_) pos_ = t.phase;    // it was moved
    inc_ = t.inc;
    count_ = t.countBeats; bar_ = std::max(1, t.beats);

    if (want_ && t.playing) starting_ = false;
    if (want_ && !t.playing && !starting_) halt();         // somebody stopped the clock
    if (press_ == 2 && !want_) {
      want_ = true; playing_ = false; bars_ = 0;
      starting_ = !t.playing;
      if (starting_) { s.startRequest = true; from_ = 0; }
      else from_ = std::max(0.0, std::floor((pos_ - count_) / bar_ + 1e-9) * bar_ + bar_);   // the next bar line
      sounding_ = { -1, -1, -1, -1, false };
    } else if (press_ == 3 && want_) {
      s.stopRequest = true;
      halt();
    }
    press_ = 0;
    wasRolling_ = t.playing;
    t.clickUntil = want_ && p[kClick] < 0.5f ? from_ + (starting_ ? 0 : count_) : 1e300;

    if (want_ && t.playing) schedule();
    publish(t);
  }

  void process(float* l, float* r, int n) override {
    if (idle_) return;
    float dl[kChunk], dr[kChunk], send[kChunk], low[kChunk];
    int at = 0;
    while (at < n) {
      while (queued_ > 0 && queue_[0].due <= now_) { play(queue_[0]); std::copy(queue_ + 1, queue_ + queued_, queue_); queued_--; }
      const int k = queued_ > 0 ? int(std::min<int64_t>(n - at, queue_[0].due - now_)) : n - at;
      std::fill(dl, dl + k, 0.0f); std::fill(dr, dr + k, 0.0f); std::fill(send, send + k, 0.0f); std::fill(low, low + k, 0.0f);
      for (DrumVoice& v : voices_) if (v.active()) v.render(dl, dr, send, k);
      room_.render(send, dl, dr, k);
      low_.render(low, k, lowTrim_);
      for (int i = 0; i < k; i++) {
        // glue: a slow-attack compressor that leaves the front of a hit alone, then a soft ceiling
        const float pk = std::max(std::abs(dl[i]), std::abs(dr[i]));
        bus_ += (pk - bus_) * (pk > bus_ ? busAtk_ : busRel_);
        const float g = 1 / (1 + squeeze_ * bus_ * 5.0f);
        const float dg = drumG_.step(), bg = bassG_.step() * low[i];
        const float x = bend(dl[i] * g) * dg * kAfterBus + bg, y = bend(dr[i] * g) * dg * kAfterBus + bg;
        l[at + i] += x * out_; r[at + i] += y * out_;
        out_ = fading_ ? std::max(0.0f, out_ - fadeOut_) : std::min(1.0f, out_ + fadeIn_);
      }
      now_ += k; at += k;
      if (fading_ && out_ <= 0) { hush(); return; }
    }
  }

 private:
  static constexpr int kChunk = 128, kVoices = 28, kQueue = 96;
  struct Event { int64_t due; int8_t what; int8_t inst; float vel; int8_t midi; char join; bool dead; uint32_t seed; };
  enum { kDrum, kLow, kLowOff };
  struct Sounding { int beat, bass, prog, key; bool minor; };

  // ---- the arrangement

  void halt() {
    want_ = playing_ = starting_ = false;
    filling_ = crash_ = false;
    queued_ = 0;
    low_.stop();
    for (DrumVoice& v : voices_) if (v.active()) v.choke(30, fs_);
    fading_ = true;
  }
  void hush() {
    for (DrumVoice& v : voices_) v.kill();
    room_.reset(); low_.reset();
    queued_ = 0; bus_ = 0; out_ = 1; fading_ = false;
    idle_ = !want_;
    offAt_ = -1;
  }

  bool changed() const {
    return beat_ != sounding_.beat || bass_ != sounding_.bass || prog_ != sounding_.prog || key_ != sounding_.key || minor_ != sounding_.minor;
  }

  // Puts everything that falls within reach of this tick on the queue. Works a beat at a time;
  // within a beat it walks the pattern's hits, whose played order is their written order.
  void schedule() {
    const double start = pos_ - count_, ahead = kLookMs * 0.001 * fs_ * inc_, end = start + inc_ * ctrl_ + ahead;
    if (!playing_) {
      if (end <= from_) return;
      playing_ = true; idle_ = false; fading_ = false;
      cur_ = int64_t(std::floor(from_ + 0.5)); bars_ = -1;
      openBeat();
    }
    for (;;) {
      const Beat& b = beats()[size_t(sounding_.beat)];
      const Pattern& pat = pattern();
      const Line& line = basses()[size_t(sounding_.bass)].in(sounding_.minor);
      if (crash_) {                                        // the bar after a fill opens on a cymbal
        if (drumsOn_) push({ due(double(cur_), start), kDrum, int8_t(Crash), float(b.crash) / 9, 0, 0, false, mix(uint32_t(cur_), 0, Crash) });
        crash_ = false;
      }
      while (hit_ < pat.first[size_t(drumBeat_) + 1]) {
        const Hit& h = pat.hits[size_t(hit_)];
        const double when = double(cur_) + b.feel.warp((double(h.at) - 4.0 * drumBeat_) / 4);
        if (when >= end) break;
        drum(b, h, when, start);
        hit_++;
      }
      while (note_ < line.first[size_t(lineBeat_) + 1]) {
        const Note& nt = line.notes[size_t(note_)];
        const double when = double(cur_) + b.feel.warp((double(nt.at) - 4.0 * lineBeat_) / 4);
        if (when >= end) break;
        lowNote(nt, when, start);
        note_++;
      }
      if (double(cur_ + 1) >= end) break;
      cur_++;
      openBeat();
    }
    if (offAt_ < end) lift(start);
  }
  void lift(double start) {
    if (offAt_ >= 0) push({ due(offAt_, start) + offLay_, kLowOff, 0, 0, 0, 0, false, 0 });
    offAt_ = -1;
  }
  const Pattern& pattern() const {
    const Beat& b = beats()[size_t(sounding_.beat)];
    return filling_ ? fills()[size_t(b.fill)].pat : b.pat;
  }
  // Which beat of a pattern this is. Bars of other lengths than four play its first beats, or start over.
  int patBeat(int bars, int bar) const { return (bar % bars) * 4 + inBar_ % 4; }

  void openBeat() {
    inBar_ = int(((cur_ % bar_) + bar_) % bar_);
    const bool line = inBar_ == 0 || bars_ < 0;
    if (line) {
      bars_++; beatBar_++; bassBar_++; progBar_++;
      crash_ = filling_;
      filling_ = false;
      if (beat_ != sounding_.beat) beatBar_ = 0;
      if (bass_ != sounding_.bass) bassBar_ = 0;
      if (prog_ != sounding_.prog || key_ != sounding_.key || minor_ != sounding_.minor) progBar_ = 0;
      sounding_ = { beat_, bass_, prog_, key_, minor_ };
      useKit();
      if (crash_ && !beats()[size_t(sounding_.beat)].crash) crash_ = false;
      fillFrom_ = fillEvery_ && (bars_ + 1) % fillEvery_ == 0 ? std::max(1, bar_ - 2) : bar_;
    }
    // a change is waiting: lead into it with whatever is left of the bar
    if (!filling_ && fillEvery_ && changed() && (beat_ != sounding_.beat || prog_ != sounding_.prog) && fillFrom_ == bar_)
      fillFrom_ = std::max(inBar_, bar_ - 2);
    if (inBar_ >= fillFrom_ && inBar_ > 0) filling_ = true;
    const Line& ln = basses()[size_t(sounding_.bass)].in(sounding_.minor);
    drumBeat_ = filling_ ? std::max(0, 4 - (bar_ - inBar_)) : patBeat(pattern().bars, beatBar_);
    lineBeat_ = patBeat(ln.bars, bassBar_);
    hit_ = pattern().first[size_t(drumBeat_)];
    note_ = ln.first[size_t(lineBeat_)];
  }

  int64_t due(double when, double start) const { return now_ + int64_t(std::ceil((when - start) / inc_ - 1e-6)); }

  void drum(const Beat& b, const Hit& h, double when, double start) {
    if (!drumsOn_) return;
    const KitSpec& k = kitSpec(kit_);
    const uint32_t seed = mix(uint32_t(cur_), uint32_t(h.at * 8), h.inst);
    Rng r(seed);
    const bool back = h.inst == Snare || h.inst == Rim || h.inst == Clap;
    const float ms = k.jitterMs * (r.bi() + r.bi()) * 0.5f * (h.inst == Kick ? 0.7f : 1.0f) + (back && h.vel >= 6 ? b.lay : back ? 0.5f * b.lay : 0.0f);
    const float vel = float(h.vel) / 9 * dbToLin(k.jitterDb * (r.bi() + r.bi()) * 0.5f);
    const int64_t at = due(when, start) + int64_t(std::lround(double(ms) * 0.001 * fs_));
    if (h.orn) {
      const double step = h.orn == 'f' ? 0.024 : 0.055;
      for (int g = h.orn == 'f' ? 1 : 2; g > 0; g--) push({ at - int64_t(g * step * fs_), kDrum, int8_t(h.inst), vel * 0.3f, 0, 0, false, seed + uint32_t(g) });
    }
    push({ at, kDrum, int8_t(h.inst), vel, 0, 0, false, seed });
  }

  const Chord& chordAt(int bar, int half) const {
    const auto& c = progressions()[size_t(sounding_.prog)].chords[sounding_.minor ? 1 : 0];
    return c[size_t(bar * 2 + half) % c.size()];
  }
  void lowNote(const Note& nt, double when, double start) {
    if (offAt_ < when) lift(start);
    if (!bassOn_) return;
    const Bass& b = basses()[size_t(sounding_.bass)];
    const Feel& f = beats()[size_t(sounding_.beat)].feel;
    const int half = inBar_ >= 2 ? 1 : 0;                   // a bar can hold two chords
    const int midi = noteFor(b, nt, sounding_.key, sounding_.minor, chordAt(progBar_, half), half ? chordAt(progBar_ + 1, 0) : chordAt(progBar_, 1));
    const uint32_t seed = mix(uint32_t(cur_), uint32_t(nt.at * 8), 77);
    Rng r(seed);
    const float ms = b.lay + 1.6f * (r.bi() + r.bi()) * 0.5f;
    const int64_t late = int64_t(std::lround(double(ms) * 0.001 * fs_));
    push({ due(when, start) + late, kLow, 0, float(nt.vel) / 9 * dbToLin(0.8f * r.bi()), int8_t(midi), nt.join, nt.kind == 'x', seed });
    const double first = double(cur_) - lineBeat_;         // where this pass of the line began
    offAt_ = nt.tied ? -1 : first + f.warp((double(nt.at) + double(nt.len)) / 4);
    offLay_ = late;
  }

  void push(Event e) {
    if (queued_ >= kQueue) return;
    if (e.due < now_) e.due = now_;                        // the very first beat cannot be early
    int i = queued_++;
    while (i > 0 && queue_[i - 1].due > e.due) { queue_[i] = queue_[i - 1]; i--; }
    queue_[i] = e;
  }

  // ---- the players

  void useKit() {
    const int k = kitChoice_ >= 0 ? kitChoice_ : int(beats()[size_t(sounding_.beat)].kit);
    if (k == kit_) return;
    kit_ = k;
    const KitSpec& s = kitSpec(k);
    room_.set(s.room);
    drive_ = dbToLin(s.drive); squeeze_ = s.squeeze;
  }

  void play(const Event& e) {
    if (e.what == kLowOff) { low_.stop(); return; }
    if (e.what == kLow) {
      const int tone = toneChoice_ >= 0 ? toneChoice_ : int(basses()[size_t(sounding_.bass)].tone);
      low_.setTone(tone);
      lowTrim_ = kBassUnit * dbToLin(bassTrim(sounding_.bass, tone));
      low_.play(e.midi, e.vel, e.join, e.dead, e.seed);
      return;
    }
    useKit();
    const Spec& s = kitSpec(kit_).inst[size_t(e.inst)];
    // one drum, one skin: a new stroke damps the last; closing the hats stops them ringing
    for (DrumVoice& v : voices_) {
      if (!v.active()) continue;
      const int i = v.inst();
      const bool hats = (e.inst == Hat || e.inst == Pedal || e.inst == Open) && (i == Open || i == Hat || i == Pedal);
      if (hats) v.choke(e.inst == Open && i != Open ? 8.0f : 14.0f, fs_);
      else if (i == e.inst && i != Ride && i != Crash && i != Bell) v.choke(i == Swish ? 60.0f : 12.0f, fs_);
    }
    // a cymbal keeps ringing under the next stroke, but three strokes deep is all one hears
    if (e.inst == Ride || e.inst == Bell || e.inst == Crash || e.inst == Tamb || e.inst == Shaker) {
      DrumVoice* old = nullptr;
      int ringing = 0;
      for (DrumVoice& c : voices_)
        if (c.active() && !c.fading() && c.inst() == e.inst) { ringing++; if (!old || c.left() < old->left()) old = &c; }
      if (ringing >= 3) old->choke(70, fs_);
    }
    DrumVoice* v = &voices_[0];
    for (DrumVoice& c : voices_) if (c.left() < v->left()) v = &c;
    v->strike(s, e.inst, e.vel, kDrumUnit * dbToLin(beatTrim(sounding_.beat, kit_)), *tables_, e.seed);
  }

  float bend(float x) const {                              // tanh-shaped, unity for small signals
    const float d = clamp(x * drive_, -3.0f, 3.0f), q = d * d;
    return d * (27 + q) / (27 + 9 * q) / drive_;
  }

  void publish(const Transport& t) {
    const auto put = [this](int i, float v) { meter[size_t(i)].store(v, std::memory_order_relaxed); };
    const double rel = pos_ - count_;
    const bool heard = want_ && t.playing && rel >= from_ - 1e-9;
    put(0, heard ? 2.0f : want_ ? 1.0f : 0.0f);
    put(1, !want_ || !t.playing ? 0.0f : rel < 0 ? float(rel) : float(rel - std::floor(rel / bar_) * bar_));
    put(2, float((std::max(0, beatBar_) & 63) + 64 * (std::max(0, bassBar_) & 63)));
    put(3, want_ ? float(sounding_.beat) : -1.0f);
    put(4, want_ ? float(sounding_.bass) : -1.0f);
    put(5, float(std::max(0, progBar_)));
    put(6, t.bpm);
    put(7, filling_ ? 1.0f : 0.0f);
    put(8, want_ && sounding_.prog >= 0 ? float((sounding_.prog * 12 + sounding_.key) * 2 + (sounding_.minor ? 1 : 0)) : -1.0f);
  }

  static constexpr double kLookMs = 14;                    // how early a hit may be
  static constexpr float kDrumUnit = 0.5f, kBassUnit = 1.0f, kAfterBus = 0.78f;

  double fs_ = 48000;
  int ctrl_ = 32;
  // parameters
  int key_ = 0, beat_ = 0, bass_ = 0, prog_ = 0, kitChoice_ = -1, toneChoice_ = -1, fillEvery_ = 0, press_ = 0;
  bool minor_ = false, drumsOn_ = true, bassOn_ = true;
  // clock
  double pos_ = 0, inc_ = 0, from_ = 0;                    // beats since the clock started; per sample; where the band enters
  int count_ = 0, bar_ = 4;
  bool want_ = false, starting_ = false, playing_ = false, wasRolling_ = false;
  int64_t now_ = 0;                                        // samples processed
  // place in the song
  Sounding sounding_{ -1, -1, -1, -1, false };
  int64_t cur_ = 0;                                        // the beat being laid out, counted from the end of the count-in
  int inBar_ = 0, bars_ = 0, beatBar_ = 0, bassBar_ = 0, progBar_ = 0, hit_ = 0, note_ = 0, fillFrom_ = 4;
  int drumBeat_ = 0, lineBeat_ = 0;                        // which beat of the pattern or fill, and of the bassline
  bool filling_ = false, crash_ = false;
  double offAt_ = -1;                                      // when the finger lifts, in beats
  int64_t offLay_ = 0;
  Event queue_[kQueue] = {};
  int queued_ = 0;
  // sound
  std::shared_ptr<const NoiseTables> tables_;
  std::array<DrumVoice, kVoices> voices_;
  Room room_;
  BassVoice low_;
  int kit_ = -1;
  float drive_ = 1, squeeze_ = 0, bus_ = 0, busAtk_ = 0, busRel_ = 0, lowTrim_ = 1;
  float out_ = 1, fadeOut_ = 0, fadeIn_ = 1;
  bool fading_ = false, idle_ = true;
  Smooth drumG_, bassG_;
};
}  // namespace

GX_MODULE(band, Band)
