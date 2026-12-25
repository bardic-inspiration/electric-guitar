#include "engine.h"
#include <algorithm>
#include <cstring>
#include "core/denormals.h"
#include "core/math.h"

namespace gx {

// ---------- latency probe ----------

void LatencyProbe::prepare(double sr) {
  sr_ = sr;
  period_ = int(0.4 * sr); emitAt_ = int(0.05 * sr);
  cap_.assign(size_t(period_) * kRounds, 0.0f);
  state_ = 0;
}
void LatencyProbe::start() {
  if (state_.load() == 1) return;
  t_ = 0; round_ = 0;
  state_ = 1;
}
void LatencyProbe::process(const float* in, float* outL, float* outR, int n) {
  for (int i = 0; i < n; i++) {
    cap_[size_t(round_) * size_t(period_) + size_t(t_)] = in[i];
    const float o = (t_ >= emitAt_ && t_ < emitAt_ + kPulse) ? 0.5f : 0.0f;
    outL[i] = outR[i] = o;
    if (++t_ >= period_) {
      t_ = 0;
      if (++round_ >= kRounds) {
        round_ = 0;
        state_ = 2;
        for (int j = i + 1; j < n; j++) outL[j] = outR[j] = 0;
        return;
      }
    }
  }
}
LatencyProbe::Result LatencyProbe::result() const {
  Result r;
  if (state_.load() != 2) return r;
  std::vector<double> found;
  float level = 0;
  for (int k = 1; k < kRounds; k++) {      // the first round lets the device settle
    const float* x = cap_.data() + size_t(k) * size_t(period_);
    // the pulse is kPulse samples wide: look for the window of that width with the most energy
    double best = 0;
    int at = -1;
    for (int i = emitAt_; i + kPulse < period_; i++) {
      double e = 0;
      for (int j = 0; j < kPulse; j++) e += std::abs(double(x[i + j]));
      if (e > best) { best = e; at = i; }
    }
    const float pk = float(best / kPulse);
    if (at < 0 || pk < 0.004f) continue;
    // reject a "peak" that is just the noise floor
    double floorSum = 0;
    for (int i = 0; i < emitAt_; i++) floorSum += std::abs(double(x[i]));
    if (pk < 6.0 * (floorSum / emitAt_) + 0.002) continue;
    found.push_back(double(at - emitAt_));
    level = std::max(level, pk);
  }
  if (found.size() < 3) return r;
  std::sort(found.begin(), found.end());
  r.valid = true;
  r.samples = found[found.size() / 2];
  r.ms = r.samples * 1000.0 / sr_;
  r.spreadSamples = found.back() - found.front();
  r.level = level;
  return r;
}

// ---------- engine ----------

Engine::Engine() {
  for (Factory make : moduleFactories()) {
    Slot s;
    s.mod = make();
    s.info = &s.mod->info();
    slots_.push_back(std::move(s));
  }
  std::stable_sort(slots_.begin(), slots_.end(), [](const Slot& a, const Slot& b) { return a.info->order < b.info->order; });
  bool stereo = false;
  for (size_t i = 0; i < slots_.size(); i++) {
    Slot& s = slots_[i];
    const ModuleInfo& inf = *s.info;
    // the chain is mono up to the first stereo module and stereo from there on
    if (inf.kind != Kind::Aux) {
      if (inf.stereo) stereo = true;
      else if (stereo && inf.kind != Kind::In) std::abort();   // a mono module placed after a stereo one
    } else {
      aux_.push_back(int(i));
    }
    s.p0 = int(refs_.size());
    for (size_t k = 0; k < inf.params.size(); k++)
      refs_.push_back({ int(i), int(k), inf.id + "." + inf.params[k].key, &inf.params[k], inf.params[k].def });
    if (inf.kind == Kind::Fx) {
      s.on = int(refs_.size());
      refs_.push_back({ int(i), -1, inf.id + ".on", nullptr, inf.defaultOn ? 1.0f : 0.0f });
    }
  }
  params_.reset(new std::atomic<float>[refs_.size()]);
  pv_.assign(refs_.size(), 0.0f);
  resetParams();
  prepare(48000);
}

Engine::~Engine() = default;

void Engine::resetParams() {
  for (size_t i = 0; i < refs_.size(); i++) params_[i].store(refs_[i].defaultValue, std::memory_order_relaxed);
}

int Engine::slotIndex(std::string_view id) const {
  for (size_t i = 0; i < slots_.size(); i++)
    if (slots_[i].info->id == id) return int(i);
  return -1;
}
int Engine::paramIndex(std::string_view id) const {
  for (size_t i = 0; i < refs_.size(); i++)
    if (refs_[i].id == id) return int(i);
  return -1;
}

void Engine::prepare(double sampleRate) {
  recorder_.stop();
  shared_.sr = sampleRate;
  shared_.ctrl = sampleRate <= 50000 ? 32 : sampleRate <= 100000 ? 64 : 128;
  shared_.tickRate = sampleRate / shared_.ctrl;
  for (auto& s : slots_) s.mod->prepare(shared_);
  limiter_.prepare(sampleRate);
  fadeStep_ = float(1.0 / (0.012 * sampleRate));
  bypassStep_ = float(1.0 / (0.008 * sampleRate));
  probe_.prepare(sampleRate);
  reset();
}

void Engine::resetModules() {
  for (auto& s : slots_) {
    s.mod->reset();
    s.mix = -1; s.running = false; s.wasOn = false;
  }
}

void Engine::reset() {
  resetModules();
  shared_.transport = Transport{};
  shared_.startRequest = false;
  ctrlRem_ = 0;
  limiter_.reset(); muteG_ = mute_.load() ? 0.0f : 1.0f; powerG_ = 0;
  cmdR_.store(cmdW_.load());
  for (double& v : modNs_) v = 0;
}

void Engine::command(int slot, int code, float value) {
  const uint32_t w = cmdW_.load(std::memory_order_relaxed);
  if (w - cmdR_.load(std::memory_order_acquire) >= kCmds) return;   // full: drop rather than block
  cmds_[w % kCmds] = { slot, code, value };
  cmdW_.store(w + 1, std::memory_order_release);
}

void Engine::drainCommands() {
  uint32_t r = cmdR_.load(std::memory_order_relaxed);
  const uint32_t w = cmdW_.load(std::memory_order_acquire);
  for (; r != w; r++) {
    const Cmd& c = cmds_[r % kCmds];
    if (c.slot >= 0 && c.slot < int(slots_.size())) slots_[size_t(c.slot)].mod->command(c.code, c.value);
  }
  cmdR_.store(r, std::memory_order_release);
}

void Engine::process(const float* const* in, int numIn, float* const* out, int numOut, int n) {
  using clock = std::chrono::steady_clock;
  const ScopedNoDenormals noDenormals;
  const auto t0 = clock::now();

  for (size_t i = 0; i < pv_.size(); i++) pv_[i] = params_[i].load(std::memory_order_relaxed);
  shared_.hostBpm = hostBpm_.load(std::memory_order_relaxed);
  drainCommands();

  const bool mute = mute_.load(std::memory_order_relaxed);
  recording_ = recorder_.active();
  const int inCh = int(pv_[size_t(slots_[0].p0) + 1] + 0.5f);
  float pkL = 0, pkR = 0, minG = 1;
  bool fault = false;
  int pos = 0;
  while (pos < n) {
    const bool tick = ctrlRem_ == 0;
    if (tick) ctrlRem_ = shared_.ctrl;
    const int k = std::min(n - pos, ctrlRem_);

    if (numIn > 0) {
      // a driver can hand over garbage (NaN, or full-scale junk while it starts): keep it out
      const float* a = in[0] + pos;
      const float* b = (numIn > 1 ? in[1] : in[0]) + pos;
      for (int i = 0; i < k; i++) {
        float x = a[i], y = b[i];
        if (!(std::abs(x) <= 8.0f)) { x = 0; fault = true; }
        if (!(std::abs(y) <= 8.0f)) { y = 0; fault = true; }
        wl_[i] = x; wr_[i] = y;
      }
    } else {
      std::memset(wl_, 0, sizeof(float) * size_t(k));
      std::memset(wr_, 0, sizeof(float) * size_t(k));
    }

    if (probe_.running()) {
      // the probe listens to the selected input channel and owns the outputs
      if (inCh == 2) for (int i = 0; i < k; i++) wl_[i] = 0.5f * (wl_[i] + wr_[i]);
      probe_.process(inCh == 1 ? wr_ : wl_, dl_, dr_, k);
      std::memcpy(wl_, dl_, sizeof(float) * size_t(k));
      std::memcpy(wr_, dr_, sizeof(float) * size_t(k));
    } else {
      float inPk = 0;
      if (recording_)
        for (int i = 0; i < k; i++) inPk = std::max({ inPk, inCh != 1 ? std::abs(wl_[i]) : 0.0f, inCh != 0 ? std::abs(wr_[i]) : 0.0f });
      segment(k, tick);
      for (int i = 0; i < k; i++) {
        const float a = std::max(std::abs(wl_[i]), std::abs(wr_[i]));
        if (!(a < 1e6f)) { fault = true; wl_[i] = wr_[i] = 0; }   // NaN, Inf or runaway
      }
      minG = std::min(minG, limiter_.process(wl_, wr_, k));
      outRing_.push(wl_, k);
      if (recording_) recorder_.push(recDry_, wl_, wr_, k, inPk);
      for (int i = 0; i < k; i++) {
        pkL = std::max(pkL, std::abs(wl_[i])); pkR = std::max(pkR, std::abs(wr_[i]));
        muteG_ += clamp((mute ? 0.0f : 1.0f) - muteG_, -fadeStep_, fadeStep_);
        powerG_ = std::min(1.0f, powerG_ + fadeStep_);
        const float g = muteG_ * powerG_;
        wl_[i] *= g; wr_[i] *= g;
      }
    }

    if (numOut > 1) {
      std::memcpy(out[0] + pos, wl_, sizeof(float) * size_t(k));
      std::memcpy(out[1] + pos, wr_, sizeof(float) * size_t(k));
    } else if (numOut == 1) {
      for (int i = 0; i < k; i++) out[0][pos + i] = 0.5f * (wl_[i] + wr_[i]);
    }
    pos += k; ctrlRem_ -= k;
  }
  for (int c = 2; c < numOut; c++) std::memset(out[c], 0, sizeof(float) * size_t(n));

  if (fault) {            // something blew up: clear every module rather than leave a NaN circulating
    resetModules();
    limiter_.reset();
    perf_.faults.fetch_add(1, std::memory_order_relaxed);
  }
  if (pkL > outPeak_[0].load(std::memory_order_relaxed)) outPeak_[0].store(pkL, std::memory_order_relaxed);
  if (pkR > outPeak_[1].load(std::memory_order_relaxed)) outPeak_[1].store(pkR, std::memory_order_relaxed);
  if (minG < limGain_.load(std::memory_order_relaxed)) limGain_.store(minG, std::memory_order_relaxed);

  // accounting
  const float us = std::chrono::duration<float, std::micro>(clock::now() - t0).count();
  const float budget = float(n) * 1e6f / float(shared_.sr), load = us / budget;
  const float a = 0.05f;
  perf_.blockUs.store(perf_.blockUs.load(std::memory_order_relaxed) * (1 - a) + us * a, std::memory_order_relaxed);
  perf_.load.store(perf_.load.load(std::memory_order_relaxed) * (1 - a) + load * a, std::memory_order_relaxed);
  if (us > perf_.peakUs.load(std::memory_order_relaxed)) perf_.peakUs.store(us, std::memory_order_relaxed);
  if (load > perf_.peakLoad.load(std::memory_order_relaxed)) perf_.peakLoad.store(load, std::memory_order_relaxed);
  if (load > 1.0f) perf_.overruns.fetch_add(1, std::memory_order_relaxed);
  perf_.blocks.fetch_add(1, std::memory_order_relaxed);
  if (profiling_.load(std::memory_order_relaxed)) {
    for (size_t i = 0; i < slots_.size() && i < size_t(kMaxSlots); i++) {
      const float m = float(modNs_[i] * 1e-3);
      perf_.moduleUs[i].store(perf_.moduleUs[i].load(std::memory_order_relaxed) * (1 - a) + m * a, std::memory_order_relaxed);
      modNs_[i] = 0;
    }
  }
}

void Engine::segment(int n, bool tick) {
  using clock = std::chrono::steady_clock;
  const bool prof = profiling_.load(std::memory_order_relaxed);
  bool stereo = false;
  int latency = 0;

  auto run = [&](size_t idx) {
    Slot& s = slots_[idx];
    Module& m = *s.mod;
    const ModuleInfo& inf = *s.info;
    const float* p = pv_.data() + s.p0;
    const clock::time_point t0 = prof ? clock::now() : clock::time_point{};

    if (inf.kind != Kind::Aux && inf.kind != Kind::In && inf.stereo && !stereo) {
      std::memcpy(wr_, wl_, sizeof(float) * size_t(n));
      stereo = true;
    }
    float* r = inf.kind == Kind::In || inf.stereo ? wr_ : nullptr;

    if (inf.kind != Kind::Fx) {
      if (tick || !s.running) { m.control(p, shared_); s.running = true; }
      m.process(wl_, r, n);
      if (inf.kind == Kind::In) {
        inRing_.push(wl_, n);
        listenTap_.push(wl_, n);
        if (recording_) std::memcpy(recDry_, wl_, sizeof(float) * size_t(n));
      }
    } else {
      const bool on = pv_[size_t(s.on)] > 0.5f;
      if (inf.tails) {
        // the module fades its own send, so its tail survives bypass; it runs until that has died away
        if (on != s.wasOn || s.mix < 0) { m.setActive(on); s.wasOn = on; s.mix = 1; }
        if (on || !m.silent()) {
          if (!s.running) { m.reset(); m.setActive(on); m.control(p, shared_); s.running = true; }
          else if (tick) m.control(p, shared_);
          m.process(wl_, r, n);
          if (on) latency += m.latency();
        } else {
          s.running = false;
        }
      } else {
        const float target = on ? 1.0f : 0.0f;
        if (s.mix < 0) s.mix = target;
        if (s.mix == 0 && target == 0) {
          s.running = false;                       // fully bypassed: costs nothing
        } else {
          if (!s.running) { m.reset(); m.control(p, shared_); s.running = true; }
          else if (tick) m.control(p, shared_);
          const bool fading = s.mix != target;
          if (fading) {
            std::memcpy(dl_, wl_, sizeof(float) * size_t(n));
            if (r) std::memcpy(dr_, wr_, sizeof(float) * size_t(n));
          }
          m.process(wl_, r, n);
          if (fading) {
            float g = s.mix;
            for (int i = 0; i < n; i++) {
              g += clamp(target - g, -bypassStep_, bypassStep_);
              wl_[i] = dl_[i] + (wl_[i] - dl_[i]) * g;
              if (r) wr_[i] = dr_[i] + (wr_[i] - dr_[i]) * g;
            }
            s.mix = g;
          }
          if (on) latency += m.latency();
        }
      }
    }
    if (prof && idx < size_t(kMaxSlots)) modNs_[idx] += std::chrono::duration<double, std::nano>(clock::now() - t0).count();
  };

  for (size_t i = 0; i < slots_.size(); i++)
    if (slots_[i].info->kind != Kind::Aux) run(i);
  if (!stereo) std::memcpy(wr_, wl_, sizeof(float) * size_t(n));
  for (int i : aux_) run(size_t(i));
  if (tick) latency_.store(latency, std::memory_order_relaxed);
}

}  // namespace gx
