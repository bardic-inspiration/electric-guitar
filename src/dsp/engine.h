// The engine: owns one instance of every module, runs them in chain order and adds what belongs
// to the rig as a whole (bypass crossfades, the safety limiter, mute, metering, CPU accounting,
// the loopback latency probe).
//
//   in 1/2 -> [IN] -> mono effects ... -> stereo effects ... -> [LOOPER] -> [OUT] -+-> limiter -> mute -> out
//                                                       metronome, band (aux) ----+
//
// Threads. process() is the audio thread: it never allocates, locks, logs or touches files.
// Everything else may be called from any other thread: parameters and telemetry are atomics and
// UI actions travel through a lock-free queue.
//
// Timing. Modules are told their parameters once per control tick (about every 0.7 ms) and ticks
// are counted in samples, not blocks, so the output does not depend on the host's buffer size.
#pragma once
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "core/limiter.h"
#include "listentap.h"
#include "module.h"
#include "recorder.h"

namespace gx {

inline constexpr int kMaxCtrl = 128;
inline constexpr int kMaxSlots = 24;

// Most recent samples of a signal, written by the audio thread and copied out by the UI.
class ScopeRing {
 public:
  explicit ScopeRing(int size = 8192) : n_(size), buf_(new std::atomic<float>[size_t(size)]) {
    for (int i = 0; i < n_; i++) buf_[size_t(i)].store(0, std::memory_order_relaxed);
  }
  void push(const float* x, int n) {
    uint32_t w = w_.load(std::memory_order_relaxed);
    for (int i = 0; i < n; i++) { buf_[w % uint32_t(n_)].store(x[i], std::memory_order_relaxed); w++; }
    w_.store(w, std::memory_order_release);
  }
  // the latest `count` samples, oldest first
  void read(float* dst, int count) const {
    const uint32_t w = w_.load(std::memory_order_acquire);
    for (int i = 0; i < count; i++) dst[i] = buf_[(w - uint32_t(count) + uint32_t(i)) % uint32_t(n_)].load(std::memory_order_relaxed);
  }
  int size() const { return n_; }

 private:
  int n_;
  std::unique_ptr<std::atomic<float>[]> buf_;
  std::atomic<uint32_t> w_{ 0 };
};

struct PerfStats {
  std::atomic<float> blockUs{ 0 };       // processing time per block, smoothed (microseconds)
  std::atomic<float> load{ 0 };          // the same as a fraction of the block's real-time budget
  std::atomic<float> peakUs{ 0 };        // worst block since clearPeaks()
  std::atomic<float> peakLoad{ 0 };
  std::atomic<uint32_t> overruns{ 0 };   // blocks that took longer than their budget
  std::atomic<uint32_t> faults{ 0 };     // times a non-finite sample forced a reset
  std::atomic<uint64_t> blocks{ 0 };
  std::atomic<float> moduleUs[kMaxSlots] = {};   // per module, per block, smoothed; only while profiling
  void clearPeaks() { peakUs = 0; peakLoad = 0; overruns = 0; }
};

// Measures the real round trip: plays clicks out, finds them at the input. Needs a cable from an
// output back to the selected input. The normal signal path is silent while it runs.
class LatencyProbe {
 public:
  struct Result {
    bool valid = false;        // a click came back
    double samples = 0, ms = 0;
    double spreadSamples = 0;  // max - min over the rounds: how stable the figure is
    float level = 0;           // peak of the returned click
  };
  void prepare(double sr);
  void start();                            // any thread
  bool running() const { return state_.load() == 1; }
  bool done() const { return state_.load() == 2; }
  Result result() const;                   // after done(); not on the audio thread
  void process(const float* in, float* outL, float* outR, int n);   // audio thread

 private:
  static constexpr int kRounds = 6, kPulse = 4;
  double sr_ = 48000;
  int period_ = 1, emitAt_ = 1, t_ = 0, round_ = 0;
  std::vector<float> cap_;
  std::atomic<int> state_{ 0 };
};

class Engine {
 public:
  struct Slot {
    std::unique_ptr<Module> mod;
    const ModuleInfo* info = nullptr;
    int p0 = 0;            // index of the module's first parameter in the flat list
    int on = -1;           // index of its on/off switch (effects only)
    // audio thread
    float mix = -1;
    bool running = false, wasOn = false;
  };
  struct ParamRef {
    int slot = 0;
    int index = 0;         // within the module, or -1 for the on/off switch
    std::string id;        // "drive.gain", "drive.on"
    const ParamDef* def = nullptr;   // null for switches
    float defaultValue = 0;
  };

  Engine();
  ~Engine();

  // Layout: fixed after construction, in chain order.
  int numSlots() const { return int(slots_.size()); }
  const Slot& slot(int i) const { return slots_[size_t(i)]; }
  int slotIndex(std::string_view id) const;
  Module& module(int i) { return *slots_[size_t(i)].mod; }
  const Module& module(int i) const { return *slots_[size_t(i)].mod; }
  int numParams() const { return int(refs_.size()); }
  const ParamRef& param(int i) const { return refs_[size_t(i)]; }
  int paramIndex(std::string_view id) const;

  // Values in real units (switches: 0 / 1). Any thread.
  void set(int i, float v) { params_[size_t(i)].store(v, std::memory_order_relaxed); }
  float get(int i) const { return params_[size_t(i)].load(std::memory_order_relaxed); }
  void set(std::string_view id, float v) { const int i = paramIndex(id); if (i >= 0) set(i, v); }
  float get(std::string_view id) const { const int i = paramIndex(id); return i >= 0 ? get(i) : 0.0f; }
  void resetParams();

  // Audio.
  void setLooperSeconds(double s) { shared_.looperSeconds = s; }
  void prepare(double sampleRate);
  void reset();
  void process(const float* const* in, int numIn, float* const* out, int numOut, int n);
  double sampleRate() const { return shared_.sr; }

  // Actions. Any thread except the audio thread.
  void command(int slot, int code, float value = 0);
  void command(std::string_view moduleId, int code, float value = 0) { const int s = slotIndex(moduleId); if (s >= 0) command(s, code, value); }
  void setMute(bool m) { mute_.store(m); }
  bool muted() const { return mute_.load(); }
  void setHostBpm(float bpm) { hostBpm_.store(bpm); }
  void setProfiling(bool on) { profiling_.store(on); }

  // Telemetry. Any thread.
  float takeOutPeak(int ch) { return outPeak_[ch].exchange(0); }
  float takeLimiterGain() { return limGain_.exchange(1); }   // lowest gain the limiter applied since the last call
  int latencySamples() const { return latency_.load(); }     // summed over enabled modules
  const ScopeRing& inScope() const { return inRing_; }
  const ScopeRing& outScope() const { return outRing_; }
  PerfStats& perf() { return perf_; }
  LatencyProbe& probe() { return probe_; }
  // Takes: the signal leaving the IN module and the output after the limiter (mute does not silence
  // a take). prepare() ends a running one, because the sample rate may change.
  Recorder& recorder() { return recorder_; }
  // The signal leaving the IN module again, for whoever listens to what is played (listener.h).
  ListenTap& listenTap() { return listenTap_; }

 private:
  void segment(int n, bool tick);
  void drainCommands();
  void resetModules();

  std::vector<Slot> slots_;
  std::vector<int> aux_;                 // slots of Kind::Aux
  std::vector<ParamRef> refs_;
  std::unique_ptr<std::atomic<float>[]> params_;
  std::vector<float> pv_;                // audio thread's copy for the current block
  Shared shared_;
  int ctrlRem_ = 0;

  float wl_[kMaxCtrl] = {}, wr_[kMaxCtrl] = {}, dl_[kMaxCtrl] = {}, dr_[kMaxCtrl] = {};
  Limiter limiter_;
  float muteG_ = 1, powerG_ = 0, fadeStep_ = 0, bypassStep_ = 0;

  struct Cmd { int slot, code; float value; };
  static constexpr uint32_t kCmds = 64;
  Cmd cmds_[kCmds] = {};
  std::atomic<uint32_t> cmdW_{ 0 }, cmdR_{ 0 };

  std::atomic<bool> mute_{ false }, profiling_{ false };
  std::atomic<float> hostBpm_{ 0 };
  std::atomic<float> outPeak_[2] = {}, limGain_{ 1 };
  std::atomic<int> latency_{ 0 };
  ScopeRing inRing_{ 8192 }, outRing_{ 8192 };
  PerfStats perf_;
  LatencyProbe probe_;
  Recorder recorder_;
  ListenTap listenTap_;
  bool recording_ = false;               // audio thread, for the current block
  float recDry_[kMaxCtrl] = {};
  double modNs_[kMaxSlots] = {};
};

}  // namespace gx
