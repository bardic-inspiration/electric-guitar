// The module contract. Every stage of the signal path, from the input trim to the metronome, is
// one self-contained Module behind this interface, in one file under modules/. The build picks
// the files up by name (cmake/GenerateRegistry.cmake), so adding a stage means adding a file.
//
// Threading: control() and process() run on the audio thread and must not allocate, lock, log or
// touch files. prepare() and reset() are called with audio stopped. meter[] is how a module shows
// something on the panel: plain atomics written on the audio thread and read by the UI.
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "param.h"

namespace gx {

enum class Kind : unsigned char {
  In,     // first in the chain; receives the two raw input channels and folds them to mono
  Fx,     // an effect with a bypass switch
  Util,   // in the chain, always on (looper)
  Out,    // master stage
  Aux,    // sums into the output after the master stage (metronome, band)
};

struct PresetDef {
  std::string name;
  std::vector<std::pair<std::string, float>> v;   // missing keys fall back to the defaults
};

struct ModuleInfo {
  std::string id, name, tag;
  int order = 50;                 // chain position, low to high
  Kind kind = Kind::Fx;
  bool defaultOn = false;
  bool stereo = false;            // false: processes the mono signal before the stereo stages
  bool tails = false;             // true: bypass only closes the module's send, so echoes ring out
  int wide = 1;                   // panel columns the card takes; 0: no card, it has a page
  std::vector<ParamDef> params;
  std::vector<PresetDef> presets;

  int paramIndex(std::string_view key) const {
    for (size_t i = 0; i < params.size(); i++)
      if (params[i].key == key) return int(i);
    return -1;
  }
  std::vector<float> defaults() const {
    std::vector<float> v;
    for (const auto& p : params) v.push_back(p.def);
    return v;
  }
  const PresetDef* preset(std::string_view name) const {
    for (const auto& p : presets)
      if (p.name == name) return &p;
    return nullptr;
  }
  std::vector<float> presetValues(const PresetDef& pr) const {
    std::vector<float> v = defaults();
    for (const auto& [k, x] : pr.v) {
      const int i = paramIndex(k);
      if (i >= 0) v[size_t(i)] = fit(params[size_t(i)], x);
    }
    return v;
  }
};

// Tempo clock shared by the metronome, the looper and synced delays. `phase` counts beats since
// the transport started, including the count-in.
struct Transport {
  bool playing = false;
  double phase = 0;        // beats, at the start of the segment being processed
  double inc = 0;          // beats per sample
  float bpm = 120;
  int beats = 4;           // per bar
  int countBeats = 0;      // length of the count-in, fixed when the transport starts
  double clickUntil = 1e300;   // the click keeps quiet from this beat on, count-in aside (the band sets it)
  double secondsPerBeat() const { return 60.0 / double(bpm); }
};

struct Shared {
  double sr = 48000;
  int ctrl = 32;               // samples per control tick
  double tickRate = 1500;      // control ticks per second
  Transport transport;
  float hostBpm = 0;           // > 0: a plugin host is dictating the tempo
  bool startRequest = false;   // a module (the looper, the band) asks the clock to start with its count-in
  bool stopRequest = false;    // or to stop
  double looperSeconds = 120;  // loop memory to reserve
};

class Module {
 public:
  virtual ~Module() = default;
  virtual const ModuleInfo& info() const = 0;

  virtual void prepare(const Shared& s) = 0;            // allocate; called before audio starts
  virtual void reset() = 0;                             // clear state, re-prime smoothing
  virtual void control(const float* p, Shared& s) = 0;  // once per control tick, before process()
  // In place. r is null for mono modules. Kind::In gets both raw input channels and leaves the
  // mono signal in l. n never exceeds Shared::ctrl.
  virtual void process(float* l, float* r, int n) = 0;

  virtual int latency() const { return 0; }             // samples, when enabled
  virtual void setActive(bool) {}                       // tails modules: open or close the send
  virtual bool silent() const { return true; }          // tails modules: nothing left ringing
  virtual void command(int /*code*/, float /*value*/) {}  // UI action, delivered on the audio thread

  // Pictures for the panel. Pure functions of the parameter values: they touch no audio state, so
  // the UI calls them on its own instance. Return false if the module has no such picture.
  // response(): magnitude in dB at each frequency. transfer(): static curve, y for each x.
  virtual bool response(const float* /*p*/, const float* /*hz*/, float* /*db*/, int /*n*/, double /*fs*/) const { return false; }
  virtual bool transfer(const float* /*p*/, const float* /*x*/, float* /*y*/, int /*n*/) const { return false; }

  std::array<std::atomic<float>, 9> meter{};
};

using Factory = std::unique_ptr<Module> (*)();
const std::vector<Factory>& moduleFactories();   // generated: one entry per file in modules/

#define GX_MODULE(file, Class) \
  std::unique_ptr<gx::Module> gx_make_##file() { return std::make_unique<Class>(); }

}  // namespace gx
