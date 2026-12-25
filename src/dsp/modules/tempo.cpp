// 10 TEMPO - the clock (BPM, beats per bar, count-in) and its click. Owns the transport that the
// looper and synced delays read. The click joins the signal after the master volume, so its
// level is its own.
// commands: 1 play/stop toggle, 2 start, 3 stop
// meters: 0 playing, 1 beat index since start (-1 stopped), 2 beats per bar, 3 count-in length in beats
#include "core/rng.h"
#include <algorithm>
#include <cmath>
#include "core/math.h"
#include "module.h"

namespace {
using namespace gx;
enum { kBpm, kBeats, kCount, kClick };

class Tempo final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "tempo"; m.name = "Tempo"; m.tag = "TP"; m.kind = Kind::Aux; m.order = 110; m.stereo = true;
      m.params = {
        pLin("bpm", "BPM", 30, 300, 120, Unit::Bpm, 1),
        pLin("beats", "Beats", 1, 12, 4, Unit::None, 1).f([](float v, const float*) { return std::to_string(int(std::lround(v))) + "/4"; }),
        pOpt("count", "Count", { "OFF", "1 BAR", "2 BAR" }, 1),
        pLin("click", "Click", 0, 1, 0.6f).f([](float v, const float*) {
          return v < 0.005f ? std::string("OFF") : std::to_string(int(std::lround(v * 100))) + "%";
        }),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override { fs_ = s.sr; reset(); }
  void reset() override {
    voice_.active = false; pendingStart_ = pendingStop_ = false; tr_ = nullptr; lastBeat_ = -1;
    meter[0] = 0; meter[1] = -1;
  }
  void command(int code, float) override {
    const bool playing = tr_ && tr_->playing;
    if (code == 1) { if (playing) pendingStop_ = true; else pendingStart_ = true; }
    else if (code == 2) pendingStart_ = true;
    else if (code == 3) pendingStop_ = true;
  }
  void control(const float* p, Shared& s) override {
    Transport& t = s.transport;
    tr_ = &t;
    t.bpm = clamp(s.hostBpm > 0 ? s.hostBpm : p[kBpm], 20.0f, 400.0f);
    t.beats = clamp(int(p[kBeats] + 0.5f), 1, 12);
    t.inc = double(t.bpm) / 60.0 / fs_;
    level_ = p[kClick];
    if (s.startRequest) { s.startRequest = false; pendingStart_ = true; }
    if (s.stopRequest) { s.stopRequest = false; pendingStop_ = true; }
    if (pendingStop_) { t.playing = false; pendingStop_ = false; pendingStart_ = false; }
    if (pendingStart_ && !t.playing) {
      t.playing = true; t.phase = 0;
      t.countBeats = clamp(int(p[kCount] + 0.5f), 0, 2) * t.beats;
      lastBeat_ = -1;
    }
    pendingStart_ = false;
    meter[0].store(t.playing ? 1.0f : 0.0f, std::memory_order_relaxed);
    meter[1].store(t.playing ? float(lastBeat_) : -1.0f, std::memory_order_relaxed);
    meter[2].store(float(t.beats), std::memory_order_relaxed);
    meter[3].store(float(t.countBeats), std::memory_order_relaxed);
  }
  void process(float* l, float* r, int n) override {
    Transport& t = *tr_;
    int trig = -1;
    if (t.playing) {
      // a beat that has begun but not sounded yet, or the one that starts inside this segment
      const int cur = int(std::floor(t.phase));
      if (cur > lastBeat_) {
        trig = 0; lastBeat_ = cur;
        strike(cur, t);
      } else {
        const double at = (double(cur + 1) - t.phase) / t.inc;
        if (at < double(n)) {
          trig = std::min(n - 1, int(std::ceil(at)));
          lastBeat_ = cur + 1;
          strike(cur + 1, t);
        }
      }
      t.phase += t.inc * n;
    }
    if (!voice_.active) return;
    for (int i = std::max(0, trig); i < n; i++) {
      const float s = voice_.next(fs_);
      l[i] += s; r[i] += s;
      if (!voice_.active) break;
    }
  }

 private:
  struct Voice {
    bool active = false;
    double t = 0;
    float f = 1000, dur = 0.05f, noise = 0.3f, gain = 0.5f;
    Rng rng{ 0xC11C4u };
    float next(double fs) {
      const float tt = float(t);
      const float tone = (std::sin(float(kTau) * f * tt) + 0.35f * std::sin(float(kTau) * f * 2.01f * tt))
                         * std::exp(-tt / (dur / 5)) * std::min(1.0f, tt / 0.0005f) * 0.5f;
      const float s = (tone + noise * rng.bi() * std::exp(-tt / 0.0015f)) * gain;
      t += 1.0 / fs;
      if (tt >= dur) active = false;
      return s;
    }
  };
  void strike(int beat, const Transport& t) {
    const bool count = beat < t.countBeats, first = beat % t.beats == 0;
    if (!count && double(beat) >= t.clickUntil) return;    // the band is keeping time
    const float g = count ? std::max(level_, 0.5f) : level_;
    if (g < 0.005f) return;
    voice_.active = true; voice_.t = 0;
    voice_.gain = g * g * (first ? 1.0f : 0.8f);
    if (count) { voice_.f = first ? 2350 : 1568; voice_.dur = first ? 0.07f : 0.06f; voice_.noise = first ? 0.6f : 0.45f; }
    else { voice_.f = first ? 1760 : 1175; voice_.dur = first ? 0.05f : 0.04f; voice_.noise = first ? 0.4f : 0.25f; }
  }

  double fs_ = 48000;
  Transport* tr_ = nullptr;
  Voice voice_;
  float level_ = 0.6f;
  int lastBeat_ = -1;
  bool pendingStart_ = false, pendingStop_ = false;
};
}  // namespace

GX_MODULE(tempo, Tempo)
