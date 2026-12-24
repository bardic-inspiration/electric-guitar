// The engine as a whole: buffer-size independence, bypass, trails, safety, latency reporting,
// the loopback probe.
#include <cstring>
#include "core/limiter.h"
#include "core/rng.h"
#include "patches.h"
#include "util.h"

using namespace gx;
using namespace gxt;

namespace {
void busy(Engine& e) {      // a patch with a bit of everything, to give the invariants something to hold
  for (const char* id : { "noise.on", "comp.on", "drive.on", "amp.on", "eq.on", "cab.on", "mod.on", "delay.on", "reverb.on" }) e.set(id, 1);
  e.set("out.vol", 0);
}
Engine& fresh(Engine& e, double sr = 48000) {
  e.setLooperSeconds(1);
  e.prepare(sr);
  return e;
}
}  // namespace

TEST(engine, output_does_not_depend_on_buffer_size) {
  const Audio in = phrase("mixed", 48000, 2);
  Audio ref;
  for (int block : { 64, 1, 17, 128, 480, 2048 }) {
    Engine e;
    fresh(e);
    busy(e);
    e.reset();
    const Audio y = render(e, in, block, 0.25);
    if (ref.l.empty()) { ref = y; continue; }
    bool same = y.l.size() == ref.l.size();
    for (size_t i = 0; same && i < y.l.size(); i++) same = y.l[i] == ref.l[i] && y.r[i] == ref.r[i];
    CHECK_MSG(same, "block size %d gives different samples than 64", block);
  }
}

TEST(engine, everything_off_is_a_wire) {
  Engine e;
  fresh(e);
  PatchBank bank(e);
  e.set("noise.on", 0); e.set("cab.on", 0); e.set("reverb.on", 0);
  e.set("out.vol", 0);
  const Audio in = phrase("lead", 48000, 1);
  const Audio y = render(e, in, 64);
  CHECK(e.latencySamples() == 0);
  double worst = 0;
  for (int i = 4800; i < in.frames(); i++) worst = std::max(worst, double(std::abs(y.l[size_t(i)] - in.l[size_t(i)]) + std::abs(y.r[size_t(i)] - in.l[size_t(i)])));
  CHECK_MSG(worst < 1e-6, "bypassed chain alters the signal by %g", worst);
}

TEST(engine, limiter_never_lets_a_sample_past_the_ceiling) {
  for (double sr : { 44100.0, 48000.0, 96000.0 }) {
    Engine e;
    fresh(e, sr);
    busy(e);
    e.set("in.gain", 24); e.set("out.vol", 6); e.set("out.trim", 18); e.set("amp.level", 12); e.set("tempo.click", 1);
    e.command("tempo", 2);
    Audio in = phrase("riff", sr, 2);
    for (float& v : in.l) v *= 4;
    const Audio y = render(e, in, 96);
    CHECK(allFinite(y));
    CHECK_MSG(peak(y.l) <= Limiter::kCeiling + 1e-5f && peak(y.r) <= Limiter::kCeiling + 1e-5f, "peak %g at %.0f Hz", double(std::max(peak(y.l), peak(y.r))), sr);
    CHECK(e.takeLimiterGain() < 0.9f);
  }
}

TEST(engine, bypass_switches_without_clicks) {
  // a low sine makes any step obvious: watch the sample-to-sample difference while toggling
  for (const char* id : { "comp.on", "drive.on", "amp.on", "eq.on", "cab.on", "mod.on", "filter.on", "pitch.on" }) {
    Engine e;
    fresh(e);
    e.set("noise.on", 0); e.set("cab.on", 0); e.set("reverb.on", 0); e.set("out.vol", 0);
    const std::vector<float> x = sine(110, 2, 48000, 0.2f);
    std::vector<float> l(x.size()), r(x.size());
    for (size_t at = 0; at + 64 <= x.size(); at += 64) {
      const int blockNo = int(at / 64);
      if (blockNo % 150 == 75) e.set(id, 1);
      if (blockNo % 150 == 0 && blockNo) e.set(id, 0);
      const float* ins[1] = { x.data() + at };
      float* outs[2] = { l.data() + at, r.data() + at };
      e.process(ins, 1, outs, 2, 64);
    }
    float jump = 0;
    for (size_t i = 4801; i < l.size(); i++) jump = std::max(jump, std::abs(l[i] - l[i - 1]));
    // the sine itself moves 0.003 per sample; a hard switch would jump by a tenth or more
    CHECK_MSG(jump < 0.05f, "%s jumps by %g", id, double(jump));
  }
}

TEST(engine, echoes_ring_out_after_bypass_and_then_cost_nothing) {
  Engine e;
  fresh(e);
  e.set("noise.on", 0); e.set("cab.on", 0); e.set("reverb.on", 0); e.set("out.vol", 0);
  e.set("delay.on", 1); e.set("delay.time", 300); e.set("delay.fdbk", 0.5f); e.set("delay.mix", 0.5f);
  const Audio in = phrase("lead", 48000, 1);
  render(e, in, 64);
  e.set("delay.on", 0);
  const Audio quiet = mono(std::vector<float>(48000 * 8, 0.0f));
  const Audio tail = render(e, quiet, 64);
  CHECK(peak(tail.l, 2000, 30000) > 0.005f);           // repeats still arriving after the switch
  CHECK(peak(tail.l, 48000 * 7) < 1e-5f);              // and gone in the end
  CHECK(!e.slot(e.slotIndex("delay")).running);       // once it has rung out the module is skipped altogether
}

TEST(engine, survives_bad_input_and_recovers) {
  Engine e;
  fresh(e);
  busy(e);
  Audio in = phrase("mixed", 48000, 1);
  in.l[10000] = std::nanf("");
  in.l[10001] = 1e30f;
  in.l[20000] = -std::numeric_limits<float>::infinity();
  const Audio y = render(e, in, 64);
  CHECK(allFinite(y));
  CHECK(e.perf().faults.load() >= 1);
  const Audio again = render(e, phrase("mixed", 48000, 1), 64);
  CHECK(allFinite(again) && rms(again.l, 24000) > -60);    // and it plays on
}

TEST(engine, random_knob_twisting_never_breaks_it) {
  for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 }) {
    Engine e;
    fresh(e, sr);
    Rng rng{ static_cast<unsigned>(sr) };
    const Audio in = phrase("mixed", sr, sr > 100000 ? 1.0 : 2.0);
    std::vector<float> l(256), r(256);
    bool ok = true;
    float pk = 0;
    for (int at = 0, k = 0; at + 256 <= in.frames(); at += 256, k++) {
      if (k % 3 == 0)
        for (int p = 0; p < e.numParams(); p++) {
          if (rng.uni() > 0.3f) continue;
          const Engine::ParamRef& ref = e.param(p);
          e.set(p, ref.def ? fromNorm(*ref.def, rng.uni()) : (rng.uni() > 0.4f ? 1.0f : 0.0f));
        }
      if (k % 11 == 0) e.command(int(rng.uni() * float(e.numSlots())), 1 + int(rng.uni() * 3));
      const float* ins[2] = { in.l.data() + at, in.l.data() + at };
      float* outs[2] = { l.data(), r.data() };
      e.process(ins, 2, outs, 2, 256);
      for (int i = 0; i < 256; i++) {
        ok = ok && std::isfinite(l[size_t(i)]) && std::isfinite(r[size_t(i)]);
        pk = std::max({ pk, std::abs(l[size_t(i)]), std::abs(r[size_t(i)]) });
      }
    }
    CHECK_MSG(ok, "non-finite output at %.0f Hz", sr);
    CHECK_MSG(pk <= Limiter::kCeiling + 1e-5f, "peak %g at %.0f Hz", double(pk), sr);
    CHECK_MSG(e.perf().faults.load() == 0, "%u internal faults at %.0f Hz", e.perf().faults.load(), sr);
  }
}

TEST(engine, reports_the_delay_it_adds) {
  // measured with a click through the linear part of each module: where does the peak come out?
  struct Case { const char* on; const char* set; float value; };
  const Case cases[] = { { "drive.on", "drive.gain", 0.0f }, { "amp.on", "amp.gain", 0.0f } };
  for (const Case& c : cases) {
    Engine e;
    fresh(e);
    e.set("noise.on", 0); e.set("cab.on", 0); e.set("reverb.on", 0); e.set("out.vol", 0);
    e.set(c.on, 1); e.set(c.set, c.value);
    std::vector<float> x(9600, 0.0f);
    x[4800] = 0.01f;
    const Audio y = render(e, mono(x), 64);
    // when does the click start to come out? (the filters around the shaper ring afterwards,
    // but nothing can arrive before the oversampler has passed it on)
    const float pk = peak(y.l);
    int first = 0;
    for (int i = 4700; i < 9600 && !first; i++) if (std::abs(y.l[size_t(i)]) > 0.2f * pk) first = i;
    const int delay = first - 4800;
    CHECK_MSG(std::abs(delay - e.latencySamples()) <= 2, "%s: reports %d samples, measures %d", c.on, e.latencySamples(), delay);
    CHECK(e.latencySamples() > 0 && e.latencySamples() <= 8);
  }
}

TEST(engine, mute_fades_and_power_up_is_soft) {
  Engine e;
  fresh(e);
  e.set("noise.on", 0); e.set("cab.on", 0); e.set("reverb.on", 0); e.set("out.vol", 0);
  const Audio tone = mono(sine(200, 1, 48000, 0.5f));
  Audio y = render(e, tone, 64);
  CHECK(std::abs(y.l[3]) < 0.01f);                      // no step at the first sample
  CHECK_NEAR(peak(y.l, 24000), 0.5, 0.01);
  e.setMute(true);
  y = render(e, tone, 64);
  float jump = 0;
  for (size_t i = 1; i < 4800; i++) jump = std::max(jump, std::abs(y.l[i] - y.l[i - 1]));
  CHECK(jump < 0.05f);
  CHECK(peak(y.l, 4800) < 1e-6f);
  e.setMute(false);
  y = render(e, tone, 64);
  CHECK_NEAR(peak(y.l, 24000), 0.5, 0.01);
}

TEST(engine, loopback_probe_measures_the_round_trip) {
  for (int delay : { 96, 331, 1200 }) {
    Engine e;
    fresh(e);
    e.probe().start();
    std::vector<float> line(size_t(delay), 0.0f);
    size_t w = 0;
    Rng rng(5);
    for (int k = 0; k < 20000 && !e.probe().done(); k++) {
      float in[64], l[64], r[64];
      // what the interface would hand back: the output, `delay` samples late, plus a little hiss
      // (the block's worth of extra delay a real device adds is part of what it measures)
      for (int i = 0; i < 64; i++) in[i] = line[(w + size_t(i)) % line.size()] * 0.7f + 0.0005f * rng.bi();
      const float* ins[1] = { in };
      float* outs[2] = { l, r };
      e.process(ins, 1, outs, 2, 64);
      for (int i = 0; i < 64; i++) { line[w] = l[i]; w = (w + 1) % line.size(); }
    }
    CHECK(e.probe().done());
    const LatencyProbe::Result res = e.probe().result();
    CHECK(res.valid);
    // the simulated loop is `delay` rounded up to whole blocks, as the feedback is block-based here
    const int expect = ((delay + 63) / 64) * 64;
    CHECK_MSG(std::abs(res.samples - expect) <= 64, "delay %d measured as %.0f", delay, res.samples);
    CHECK(res.spreadSamples <= 2);
  }
  // nothing connected: says so instead of guessing
  Engine e;
  fresh(e);
  e.probe().start();
  const Audio quiet = mono(std::vector<float>(48000 * 3, 0.0f));
  render(e, quiet, 64);
  CHECK(e.probe().done() && !e.probe().result().valid);
}

TEST(engine, input_and_output_layouts) {
  const Audio in = phrase("lead", 48000, 0.5);
  Engine e;
  fresh(e);
  e.set("out.vol", 0);
  std::vector<float> o(512);
  float* outs1[1] = { o.data() };
  const float* ins[1] = { in.l.data() };
  e.process(ins, 1, outs1, 1, 512);                    // mono out
  e.process(nullptr, 0, outs1, 1, 512);                // no input at all
  std::vector<float> a(512), b(512), c(512, 1.0f), d(512, 1.0f);
  float* outs4[4] = { a.data(), b.data(), c.data(), d.data() };
  e.process(ins, 1, outs4, 4, 512);                    // extra outputs are cleared
  CHECK(peak(c) == 0 && peak(d) == 0);
  CHECK(e.perf().blocks.load() == 3);
  float inScope[256];
  e.inScope().read(inScope, 256);
  CHECK(e.takeOutPeak(0) >= 0);
}

TEST(engine, ui_commands_reach_modules) {
  Engine e;
  fresh(e);
  e.set("out.vol", 0); e.set("tempo.click", 1); e.set("tempo.bpm", 240);
  const Audio quiet = mono(std::vector<float>(48000, 0.0f));
  CHECK(peak(render(e, quiet, 64).l) < 1e-6f);
  e.command("tempo", 2);
  CHECK(peak(render(e, quiet, 64).l) > 0.02f);         // the click is running
  CHECK(e.module(e.slotIndex("tempo")).meter[0].load() > 0.5f);
  e.command("tempo", 3);
  render(e, quiet, 64);
  CHECK(peak(render(e, quiet, 64).l) < 1e-4f);
  // a host can dictate the tempo
  e.setHostBpm(90);
  render(e, quiet, 64);
  e.command("tempo", 2);
  const Audio y = render(e, mono(std::vector<float>(96000, 0.0f)), 64);
  std::vector<int> onsets;
  for (int i = 0; i < int(y.l.size()); i++)
    if (std::abs(y.l[size_t(i)]) > 0.02f && (onsets.empty() || i - onsets.back() > 4000)) onsets.push_back(i);
  CHECK(onsets.size() >= 3);
  if (onsets.size() >= 3) CHECK_NEAR(onsets[2] - onsets[1], 32000, 4);
}

TEST(engine, parameter_ids_are_stable_names) {
  Engine e;
  for (const char* id : { "in.gain", "in.ch", "noise.on", "noise.thresh", "comp.ratio", "pitch.shift", "filter.mode", "drive.gain", "amp.model", "amp.on",
                          "eq.freq", "cab.model", "mod.type", "delay.sync", "reverb.decay", "looper.level", "out.vol", "out.trim", "tempo.bpm" })
    CHECK_MSG(e.paramIndex(id) >= 0, "missing %s", id);
  CHECK(e.paramIndex("in.on") < 0 && e.paramIndex("out.on") < 0);   // only effects have a bypass
  e.set("drive.gain", 0.7f);
  CHECK_NEAR(e.get("drive.gain"), 0.7, 1e-6);
  e.resetParams();
  CHECK_NEAR(e.get("drive.gain"), 0.5, 1e-6);
  CHECK(e.get("noise.on") == 1 && e.get("drive.on") == 0);
}
