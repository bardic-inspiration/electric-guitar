// Every module on its own: does what its panel says, stays finite, and leaves silence silent.
#include "core/math.h"
#include "util.h"

using namespace gx;
using namespace gxt;

TEST(modules, every_module_is_well_formed) {
  std::vector<std::string> ids;
  int lastOrder = -1;
  Engine e;
  CHECK(e.numSlots() >= 15 && e.numSlots() <= kMaxSlots);
  for (int s = 0; s < e.numSlots(); s++) {
    const ModuleInfo& m = *e.slot(s).info;
    CHECK_MSG(std::find(ids.begin(), ids.end(), m.id) == ids.end(), "duplicate id %s", m.id.c_str());
    ids.push_back(m.id);
    CHECK(m.order >= lastOrder);
    lastOrder = m.order;
    CHECK(!m.name.empty() && !m.tag.empty() && (m.wide == 0 || m.params.size() <= 8));     // eight knobs fit a card
    for (const ParamDef& p : m.params) {
      CHECK_MSG(p.max > p.min && p.def >= p.min && p.def <= p.max, "%s.%s range", m.id.c_str(), p.key.c_str());
      CHECK(!p.log || p.min > 0);
      CHECK(!show(p, p.def).empty());
    }
    for (const PresetDef& pr : m.presets)
      for (const auto& [k, v] : pr.v) {
        const int i = m.paramIndex(k);
        CHECK_MSG(i >= 0, "%s preset %s: no parameter %s", m.id.c_str(), pr.name.c_str(), k.c_str());
        if (i >= 0) CHECK_MSG(v >= m.params[size_t(i)].min - 1e-6f && v <= m.params[size_t(i)].max + 1e-6f, "%s preset %s: %s out of range", m.id.c_str(), pr.name.c_str(), k.c_str());
      }
  }
}

TEST(modules, silence_in_silence_out_and_every_preset_is_finite) {
  const Audio quiet = mono(std::vector<float>(24000, 0.0f));
  const Audio played = phrase("mixed", 48000, 1.5);
  for (Factory f : moduleFactories()) {
    auto m = f();
    const ModuleInfo& inf = m->info();
    if (inf.kind == Kind::Aux) continue;
    const Audio z = runModule(*m, {}, quiet);
    CHECK_MSG(peak(z.l) < 1e-6f && peak(z.r) < 1e-6f, "%s makes sound out of nothing (%g)", inf.id.c_str(), double(peak(z.l)));
    std::vector<std::string> names = { "" };
    for (const auto& p : inf.presets) names.push_back(p.name);
    for (const auto& name : names) {
      auto fresh = f();
      const Audio y = runModule(*fresh, presetValues(*fresh, name), played, 0.5);
      CHECK_MSG(allFinite(y), "%s [%s] is not finite", inf.id.c_str(), name.c_str());
      CHECK_MSG(peak(y.l) < 8.0f, "%s [%s] peaks at %g", inf.id.c_str(), name.c_str(), double(peak(y.l)));
      CHECK_MSG(peak(y.l) > 1e-4f, "%s [%s] is silent", inf.id.c_str(), name.c_str());
    }
  }
}

TEST(modules, input_trim_and_channel_select) {
  auto m = makeModule("in");
  Audio in;
  in.sr = 48000;
  in.l = sine(440, 0.3, 48000, 0.1f);
  in.r = sine(660, 0.3, 48000, 0.2f);
  const size_t n = in.l.size();
  Audio y = runModule(*m, with(*m, { { "gain", 6 }, { "ch", 0 } }), in);
  CHECK_NEAR(rms(y.l, n / 2), -20 - 3.01 + 6, 0.1);
  auto m2 = makeModule("in");
  y = runModule(*m2, with(*m2, { { "gain", 0 }, { "ch", 1 } }), in);
  CHECK_NEAR(rms(y.l, n / 2), -13.98 - 3.01, 0.1);
  auto m3 = makeModule("in");
  y = runModule(*m3, with(*m3, { { "gain", 0 }, { "ch", 2 } }), in);
  CHECK_NEAR(rms(y.l, n / 2), 10 * std::log10((0.01 + 0.04) / 8), 0.2);   // the two channels averaged
}

TEST(modules, gate_closes_on_hum_and_opens_on_notes) {
  auto m = makeModule("noise");
  // hum at -70 dB, then a note, then hum again
  std::vector<float> x = sine(100, 2.0, 48000, 0.0003f);
  const std::vector<float> note = sine(220, 0.5, 48000, 0.2f);
  for (size_t i = 0; i < note.size(); i++) x[36000 + i] += note[i];
  const Audio y = runModule(*m, with(*m, { { "thresh", -50 }, { "release", 60 }, { "depth", 60 } }), mono(x));
  CHECK(rms(y.l, 20000, 34000) < -70 - 3 - 50);            // closed: the hum is pushed down by the depth
  CHECK_NEAR(rms(y.l, 40000, 58000), rms(x, 40000, 58000), 0.2);   // open: the note passes untouched
  CHECK(rms(y.l, 80000, 95000) < -70 - 3 - 50);            // and it closes again afterwards
}

TEST(modules, compressor_follows_its_curve) {
  for (float level : { -30.0f, -10.0f, 0.0f }) {
    auto m = makeModule("comp");
    const float amp = dbToLin(level);
    const Audio y = runModule(*m, with(*m, { { "thresh", -24 }, { "ratio", 4 }, { "attack", 1 }, { "release", 50 }, { "level", 0 }, { "mix", 1 } }),
                              mono(sine(1000, 1.0, 48000, amp)));
    const double out = 20 * std::log10(double(peak(y.l, 24000)));
    const double want = level < -24 - 3 ? level : -24 + (level + 24) / 4;       // above the 6 dB knee
    CHECK_NEAR(out, want, 0.6);
    CHECK_NEAR(m->meter[0].load(), level - want, 1.0);                           // the meter shows the reduction
  }
  auto dry = makeModule("comp");
  const Audio y = runModule(*dry, with(*dry, { { "thresh", -40 }, { "ratio", 20 }, { "level", 12 }, { "mix", 0 } }), mono(sine(1000, 0.5, 48000, 0.5f)));
  CHECK_NEAR(peak(y.l, 12000), 0.5, 1e-4);                  // mix 0 is the dry signal
}

TEST(modules, filter_modes_filter) {
  const Audio noise = mono(whiteNoise(2, 48000, 0.05f));
  auto run = [&](float mode) {
    auto m = makeModule("filter");
    return runModule(*m, with(*m, { { "mode", mode }, { "freq", 800 }, { "reso", 1 }, { "env", 0 }, { "depth", 0 } }), noise).l;
  };
  const std::vector<float> lp = run(0), bp = run(1), hp = run(2);
  // white noise has 15 dB more energy in the 6.4 kHz band than in the 200 Hz one to begin with
  CHECK(bandDb(lp, 200) > bandDb(lp, 6400) + 15);
  CHECK(bandDb(hp, 6400) > bandDb(hp, 100) + 40);
  CHECK(bandDb(bp, 800) > bandDb(bp, 100) + 20 && bandDb(bp, 800) > bandDb(bp, 6400) + 4);
  // the envelope opens it: louder playing, higher cutoff
  auto m = makeModule("filter");
  runModule(*m, with(*m, { { "mode", 1 }, { "freq", 300 }, { "env", 0.8f } }), mono(sine(220, 0.5, 48000, 0.02f)));
  const float soft = m->meter[0].load();
  auto m2 = makeModule("filter");
  runModule(*m2, with(*m2, { { "mode", 1 }, { "freq", 300 }, { "env", 0.8f } }), mono(sine(220, 0.5, 48000, 0.3f)));
  CHECK(m2->meter[0].load() > soft * 2);
}

TEST(modules, drive_keeps_level_while_gain_changes_character) {
  const Audio in = phrase("mixed", 48000, 3);
  auto m0 = makeModule("drive");
  const int modes = int(m0->info().params[0].opts.size());
  for (int mode = 0; mode < modes; mode++) {
    double lo = 1e9, hi = -1e9, crestLow = 0, crestHigh = 0;
    for (float g : { 0.3f, 0.65f, 1.0f }) {
      auto m = makeModule("drive");
      const Audio y = runModule(*m, with(*m, { { "mode", float(mode) }, { "gain", g }, { "level", 0 } }), in);
      const double l = loudness(y);
      lo = std::min(lo, l); hi = std::max(hi, l);
      (g < 0.5f ? crestLow : crestHigh) = peakDb(y.l.data(), y.frames()) - rmsDb(y.l.data(), y.frames());
    }
    CHECK_MSG(hi - lo < 5.0, "mode %d: loudness moves %.1f dB across the gain range", mode, hi - lo);
    CHECK_MSG(crestHigh < crestLow + 3.0, "mode %d: gain should not make it spikier (%.1f -> %.1f)", mode, crestLow, crestHigh);
  }
  // the curve shown on the panel is a saturating one
  std::vector<float> x(64), y(64);
  for (int i = 0; i < 64; i++) x[size_t(i)] = -1.0f + 2.0f * float(i) / 63.0f;
  CHECK(m0->transfer(m0->info().defaults().data(), x.data(), y.data(), 64));
  CHECK(y[63] > 0 && y[0] < 0 && std::abs(y[32]) < 0.1f);
}

TEST(modules, amp_gain_is_tone_not_volume) {
  const Audio in = phrase("mixed", 48000, 4);
  auto cabOf = [&](const Audio& a) { auto c = makeModule("cab"); return runModule(*c, {}, a); };
  auto m0 = makeModule("amp");
  const int models = int(m0->info().params[0].opts.size());
  for (int model = 0; model < models; model++) {
    double lo = 1e9, hi = -1e9;
    for (float g : { 0.0f, 0.2f, 0.45f, 0.7f, 1.0f }) {
      auto m = makeModule("amp");
      const Audio y = cabOf(runModule(*m, with(*m, { { "model", float(model) }, { "gain", g } }), in));
      const double l = loudness(y);
      lo = std::min(lo, l); hi = std::max(hi, l);
    }
    CHECK_MSG(hi - lo < 2.0, "model %d: loudness moves %.1f dB across the gain range", model, hi - lo);
  }
}

TEST(modules, amp_tone_controls_do_what_they_say) {
  const Audio noise = mono(whiteNoise(2, 48000, 0.002f));     // small signal: the amp is linear here
  const struct { const char* knob; float hz; double least; } knobs[] = { { "bass", 80, 6 }, { "mid", 500, 3 }, { "treble", 4000, 6 }, { "pres", 7000, 4 } };
  for (float model : { 0.0f, 1.0f, 3.0f }) {
    for (const auto& k : knobs) {
      double level[2], drawn[2];
      for (int end = 0; end < 2; end++) {
        auto m = makeModule("amp");
        const std::vector<float> p = with(*m, { { "model", model }, { k.knob, float(end) } });
        level[end] = bandDb(runModule(*m, p, noise).l, k.hz);
        float db = 0;
        CHECK(m->response(p.data(), &k.hz, &db, 1, 48000));
        drawn[end] = db;
      }
      CHECK_MSG(level[1] - level[0] > k.least, "model %.0f %s moves %.0f Hz by only %.1f dB", double(model), k.knob, double(k.hz), level[1] - level[0]);
      // the curve the panel draws moves the way the audio does
      CHECK_MSG(std::abs((level[1] - level[0]) - (drawn[1] - drawn[0])) < 1.5, "model %.0f %s: drawn %.1f dB, measured %.1f dB", double(model), k.knob, drawn[1] - drawn[0], level[1] - level[0]);
    }
  }
}

TEST(modules, eq_and_cab_draw_what_they_do) {
  const float hz[] = { 80, 200, 800, 2500, 6000 };
  for (const char* id : { "eq", "cab" }) {
    auto proto = makeModule(id);
    for (const auto& pr : proto->info().presets) {
      const std::vector<float> p = presetValues(*proto, pr.name);
      float db[5];
      CHECK(proto->response(p.data(), hz, db, 5, 48000));
      for (int i = 0; i < 5; i++) {
        auto m = makeModule(id);
        const double got = gainAt([&](const Audio& a) { return runModule(*m, p, a); }, hz[i]);
        CHECK_MSG(std::abs(got - double(db[i])) < 0.4, "%s [%s] at %.0f Hz: drawn %.1f, measured %.1f", id, pr.name.c_str(), double(hz[i]), double(db[i]), got);
      }
    }
  }
}

TEST(modules, modulation_types) {
  const Audio in = phrase("chords", 48000, 2);
  auto m0 = makeModule("mod");
  const auto run = [&](std::initializer_list<std::pair<const char*, float>> kv) { auto m = makeModule("mod"); return runModule(*m, with(*m, kv), in); };
  // chorus widens: the two sides differ
  Audio y = run({ { "type", 0 }, { "depth", 0.6f }, { "mix", 0.5f } });
  CHECK(fingerprint(y).width > 0.05);
  // mix 0 on the pitch-modulating types is the dry signal
  for (float t : { 0.0f, 1.0f, 2.0f, 3.0f }) {
    y = run({ { "type", t }, { "mix", 0 } });
    double worst = 0;
    for (int i = 0; i < in.frames(); i++) worst = std::max(worst, double(std::abs(y.l[size_t(i)] - in.l[size_t(i)])));
    CHECK_MSG(worst < 1e-5, "type %.0f at mix 0 differs from dry by %g", double(t), worst);
  }
  // tremolo at full depth swings the level at its rate
  const Audio tone = mono(sine(440, 2, 48000, 0.2f));
  auto tr = makeModule("mod");
  y = runModule(*tr, with(*tr, { { "type", 4 }, { "rate", 5 }, { "depth", 1 }, { "fdbk", 0 }, { "mix", 0 } }), tone);
  float lo = 1, hi = 0;
  for (size_t at = 24000; at + 480 <= 72000; at += 480) { const float p = peak(y.l, at, at + 480); lo = std::min(lo, p); hi = std::max(hi, p); }
  CHECK(lo < 0.03f && hi > 0.2f);
  // double tracking: the left stays the take you played, the right arrives later
  y = run({ { "type", 5 }, { "depth", 0.5f }, { "fdbk", 0.4f }, { "mix", 1 } });
  CHECK(fingerprint(y).width > 0.3);
  CHECK(std::abs(loudness(mono(y.l)) - loudness(mono(y.r))) < 3.0);
}

TEST(modules, delay_echoes_on_time_and_in_tempo) {
  std::vector<float> x(96000, 0.0f);
  x[1000] = 0.5f;
  auto firstEcho = [&](const std::vector<float>& y) {
    size_t at = 0;
    for (size_t i = 1400; i < y.size(); i++) if (std::abs(y[i]) > std::abs(y[at]) || at == 0) at = i;
    return int(at) - 1000;
  };
  auto m = makeModule("delay");
  Audio y = runModule(*m, with(*m, { { "mode", 0 }, { "time", 250 }, { "sync", 0 }, { "fdbk", 0.5f }, { "tone", 1 }, { "mix", 0.5f } }), mono(x));
  CHECK_NEAR(firstEcho(y.l), 12000, 3);
  // each repeat is the feedback amount quieter
  const double e1 = rms(y.l, 12900, 13200), e2 = rms(y.l, 24900, 25200);
  CHECK_NEAR(e1 - e2, 6.0, 1.5);
  // synced: a dotted eighth at 120 BPM is 375 ms
  Shared sh;
  sh.transport.bpm = 120;
  auto m2 = makeModule("delay");
  y = runModule(*m2, with(*m2, { { "mode", 0 }, { "time", 250 }, { "sync", 2 }, { "fdbk", 0 }, { "tone", 1 }, { "mix", 0.5f } }), mono(x), 0, &sh);
  CHECK_NEAR(firstEcho(y.l), 18000, 3);
  // ping-pong alternates sides
  auto m3 = makeModule("delay");
  y = runModule(*m3, with(*m3, { { "mode", 2 }, { "time", 200 }, { "sync", 0 }, { "fdbk", 0.6f }, { "mix", 0.5f } }), mono(x));
  const double l1 = rms(y.l, 10400, 11400), r1 = rms(y.r, 10400, 11400), l2 = rms(y.l, 20000, 21000), r2 = rms(y.r, 20000, 21000);
  CHECK((l1 - r1) * (l2 - r2) < 0 && std::abs(l1 - r1) > 6);
}

TEST(modules, delay_and_reverb_ring_out_then_rest) {
  for (const char* id : { "delay", "reverb" }) {
    auto m = makeModule(id);
    Shared s;
    s.looperSeconds = 1;
    m->prepare(s);
    m->reset();
    m->setActive(true);
    const std::vector<float> p = m->info().defaults();
    const Audio in = phrase("chords", 48000, 1);
    std::vector<float> l = in.l, r = in.l;
    for (size_t at = 0; at + 32 <= l.size(); at += 32) { m->control(p.data(), s); m->process(l.data() + at, r.data() + at, 32); }
    CHECK(!m->silent());
    m->setActive(false);                    // bypassed: the send closes, what is inside keeps sounding
    std::vector<float> zl(32), zr(32);
    float after = 0;
    int ticks = 0;
    for (; ticks < 1500 * 30 && !m->silent(); ticks++) {
      std::fill(zl.begin(), zl.end(), 0.0f); std::fill(zr.begin(), zr.end(), 0.0f);
      m->control(p.data(), s);
      m->process(zl.data(), zr.data(), 32);
      if (ticks > 20 && ticks < 400) after = std::max(after, peak(zl));
    }
    CHECK_MSG(after > 1e-3f, "%s: the tail was cut (%g)", id, double(after));
    CHECK_MSG(m->silent(), "%s never comes to rest", id);
  }
}

TEST(modules, reverb_decays_as_long_as_the_knob_says) {
  std::vector<float> x(48000 * 7, 0.0f);
  const std::vector<float> burst = whiteNoise(0.004, 48000, 0.5f);       // a clap
  for (size_t i = 0; i < burst.size(); i++) x[1900 + i] = burst[i];
  for (int type = 0; type < 5; type++) {
    for (float decay : { 0.8f, 2.5f }) {
      auto m = makeModule("reverb");
      const Audio y = runModule(*m, with(*m, { { "type", float(type) }, { "decay", decay }, { "pre", 0 }, { "tone", 0.7f }, { "mix", 1 } }), mono(x));
      CHECK(allFinite(y));
      // Schroeder integration on the wet part (the dry click is over by 2100)
      std::vector<double> ed(y.l.size() + 1, 0.0);
      for (size_t i = y.l.size(); i-- > 2100;) ed[i] = ed[i + 1] + double(y.l[i]) * y.l[i];
      auto when = [&](double db) { for (size_t i = 2100; i < y.l.size(); i++) if (10 * std::log10(ed[i] / ed[2100] + 1e-30) < db) return double(i); return double(y.l.size()); };
      const double rt = (when(-35) - when(-5)) / 48000.0 * 2.0;
      CHECK_MSG(rt > decay * 0.7 && rt < decay * 1.35, "type %d decay %.1f s measures %.2f s", type, double(decay), rt);
      Audio tail = y;
      tail.l.erase(tail.l.begin(), tail.l.begin() + 2400); tail.r.erase(tail.r.begin(), tail.r.begin() + 2400);
      CHECK_MSG(fingerprint(tail).width > 0.3, "type %d is narrow (%.2f)", type, fingerprint(tail).width);
    }
  }
}

TEST(modules, reverb_level_is_steady_across_decay_and_type) {
  const Audio in = phrase("chords", 48000, 4);
  double lo = 1e9, hi = -1e9;
  for (int type = 0; type < 5; type++)
    for (float decay : { 0.6f, 2.0f, 6.0f }) {
      auto m = makeModule("reverb");
      Audio y = runModule(*m, with(*m, { { "type", float(type) }, { "decay", decay }, { "mix", 1 } }), in, 0);
      for (size_t i = 0; i < y.l.size(); i++) { y.l[i] -= in.l[i]; y.r[i] -= in.l[i]; }    // the dry signal passes at unity: remove it
      const double l = rms(y.l, 48000);
      lo = std::min(lo, l); hi = std::max(hi, l);
      if (gxt::state().update) std::printf("    type %d decay %.1f: wet %.1f dB\n", type, double(decay), l);
    }
  CHECK_MSG(hi - lo < 7.0, "wet level spans %.1f dB", hi - lo);
}

TEST(modules, pitch_module_shifts_and_blends) {
  const Audio tone = mono(sine(220, 1.5, 48000, 0.2f));
  auto m = makeModule("pitch");
  Audio y = runModule(*m, with(*m, { { "shift", 12 }, { "fine", 0 }, { "tone", 1 }, { "mix", 1 } }), tone);
  CHECK(bandDb(y.l, 440, 48000, 0.2) > bandDb(y.l, 220, 48000, 0.2) + 20);
  auto m2 = makeModule("pitch");
  y = runModule(*m2, with(*m2, { { "shift", -12 }, { "mix", 0 } }), tone);
  CHECK(bandDb(y.l, 220, 48000, 0.2) > bandDb(y.l, 110, 48000, 0.2) + 40);     // mix 0: only the played note
}

TEST(modules, looper_records_plays_overdubs_and_clears) {
  auto m = makeModule("looper");
  Shared s;
  s.looperSeconds = 2;
  m->prepare(s);
  m->reset();
  const std::vector<float> p = with(*m, { { "level", 0 }, { "sync", 0 } });
  const std::vector<float> note = sine(330, 0.5, 48000, 0.2f);
  std::vector<float> out;
  auto run = [&](const std::vector<float>* src, int samples) {
    for (int at = 0; at < samples; at += 32) {
      float l[32], r[32];
      for (int i = 0; i < 32; i++) l[i] = r[i] = src && size_t(at + i) < src->size() ? (*src)[size_t(at + i)] : 0.0f;
      m->control(p.data(), s);
      m->process(l, r, 32);
      out.insert(out.end(), l, l + 32);
    }
  };
  m->command(1, 0);            // record
  run(&note, 24000);
  CHECK(m->meter[0].load() == 2);
  m->command(1, 0);            // close the loop: it plays
  run(nullptr, 48000);         // two more passes, nothing played
  CHECK(m->meter[0].load() == 3);
  CHECK_NEAR(m->meter[2].load(), 0.5, 0.01);
  CHECK_NEAR(rms(out, 30000, 44000), -14 - 3, 1.0);     // the loop comes back at the level it went in
  CHECK_NEAR(rms(out, 54000, 68000), -14 - 3, 1.0);
  m->command(2, 0);            // stop
  run(nullptr, 9600);
  CHECK(peak(out, out.size() - 4800) < 1e-4f);
  m->command(2, 0);            // play again
  run(nullptr, 9600);
  CHECK(peak(out, out.size() - 4800) > 0.1f);
  m->command(3, 0);            // clear
  run(nullptr, 9600);
  CHECK(m->meter[0].load() == 0 && peak(out, out.size() - 4800) < 1e-4f);
}

TEST(modules, metronome_clicks_on_the_beat) {
  auto m = makeModule("tempo");
  Shared s;
  m->prepare(s);
  m->reset();
  const std::vector<float> p = with(*m, { { "bpm", 150 }, { "beats", 4 }, { "count", 0 }, { "click", 1 } });
  m->command(2, 0);
  std::vector<float> out;
  for (int at = 0; at < 96000; at += 32) {
    float l[32] = {}, r[32] = {};
    m->control(p.data(), s);
    m->process(l, r, 32);
    out.insert(out.end(), l, l + 32);
  }
  // onsets: 150 BPM is one click every 19200 samples
  std::vector<int> onsets;
  for (int i = 0; i < int(out.size()); i++)
    if (std::abs(out[size_t(i)]) > 0.02f && (onsets.empty() || i - onsets.back() > 4000)) onsets.push_back(i);
  CHECK(onsets.size() == 5);
  for (size_t k = 1; k < onsets.size(); k++) CHECK_NEAR(onsets[k] - onsets[k - 1], 19200, 2);
  CHECK(s.transport.playing && s.transport.bpm == 150);
  m->command(3, 0);
  for (int k = 0; k < 400; k++) { float l[32] = {}, r[32] = {}; m->control(p.data(), s); m->process(l, r, 32); }
  CHECK(!s.transport.playing);
}

TEST(modules, output_volume_and_patch_trim) {
  const Audio in = mono(sine(440, 0.3, 48000, 0.1f));
  auto m = makeModule("out");
  Audio y = runModule(*m, with(*m, { { "vol", -6 }, { "trim", 4 } }), in);
  CHECK_NEAR(rms(y.l, 7200), -20 - 3.01 - 2, 0.05);
  auto m2 = makeModule("out");
  y = runModule(*m2, with(*m2, { { "vol", -60 }, { "trim", 0 } }), in);
  CHECK(peak(y.l) < 1e-6f);                 // fully down is off, not just quiet
}
