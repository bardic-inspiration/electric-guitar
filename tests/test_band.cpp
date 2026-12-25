// The backing band: the repertoire is well formed and in key, hits land where they should at any
// tempo, rate and block size, and it starts, changes and stops without disturbing anything else.
#include <cstring>
#include <map>
#include <set>
#include "band/bass.h"
#include "band/drums.h"
#include "band/patterns.h"
#include "patches.h"
#include "util.h"

using namespace gx;
using namespace gxt;

namespace {
constexpr double kDrumTarget = -25.5, kBassTarget = -26.0;    // as in tools/gx.cpp

void quietRig(Engine& e, double sr = 48000) {
  e.setLooperSeconds(4);
  e.prepare(sr);
  for (int s = 0; s < e.numSlots(); s++) if (e.slot(s).on >= 0) e.set(e.slot(s).on, 0);
  e.set("tempo.count", 0); e.set("band.fill", 0);
}
Audio run(Engine& e, double seconds, int block = 64) {
  Audio in;
  in.sr = e.sampleRate();
  in.l.assign(size_t(seconds * in.sr), 0.0f);
  return render(e, in, block);
}
int beatNamed(const char* n) { for (size_t i = 0; i < band::beats().size(); i++) if (band::beats()[i].name == n) return int(i); fail(__FILE__, __LINE__, std::string("no beat ") + n); return 0; }
int bassNamed(const char* n) { for (size_t i = 0; i < band::basses().size(); i++) if (band::basses()[i].name == n) return int(i); fail(__FILE__, __LINE__, std::string("no bassline ") + n); return 0; }
float meterOf(Engine& e, const char* mod, int k) { return e.module(e.slotIndex(mod)).meter[size_t(k)].load(); }

// first sample near `at` where the treble jumps out of what came before, or -1
int onset(const std::vector<float>& x, int at, int reach) {
  const auto edge = [&](int i) { return std::abs(x[size_t(i)] - 2 * x[size_t(i - 1)] + x[size_t(i - 2)]); };
  const int from = std::max(2, at - reach), to = std::min(int(x.size()), at + reach);
  float before = 2e-4f;
  for (int i = std::max(2, from - reach); i < from; i++) before = std::max(before, edge(i));
  for (int i = from; i < to; i++) if (edge(i) > 2.5f * before) return i;
  return -1;
}
}  // namespace

TEST(band, repertoire_is_well_formed) {
  std::set<std::string> seen;
  CHECK(band::beats().size() >= 16 && band::beats().size() <= 24 && band::basses().size() >= 16 && band::basses().size() <= 26);
  int last = 0;
  for (const auto& b : band::beats()) {
    CHECK_MSG(seen.insert("beat " + b.name).second, "two beats called %s", b.name.c_str());
    CHECK_MSG(b.energy >= last && b.energy <= 10, "%s is out of order", b.name.c_str());
    last = b.energy;
    CHECK(b.bpm >= 50 && b.bpm <= 200 && b.fill >= 0 && b.fill < int(band::fills().size()));
    CHECK(int(b.pat.first.size()) == b.pat.beats() + 1 && b.pat.first.back() == int(b.pat.hits.size()));
    float at = -1;
    std::set<int> kicks, backs;
    for (const auto& h : b.pat.hits) {
      CHECK_MSG(h.at >= at && h.at < float(b.pat.bars * 16) && h.vel >= 1 && h.vel <= 9, "%s: hit at %g", b.name.c_str(), double(h.at));
      at = h.at;
      if (h.inst == band::Kick) kicks.insert(int(h.at));
      if (h.inst == band::Snare || h.inst == band::Rim) backs.insert(int(h.at));
    }
    CHECK_MSG(!kicks.empty() && !backs.empty(), "%s has no kick or no backbeat", b.name.c_str());
  }
  last = 0;
  for (const auto& b : band::basses()) {
    CHECK_MSG(seen.insert("bass " + b.name).second, "two basslines called %s", b.name.c_str());
    CHECK_MSG(b.energy >= last && b.energy <= 10, "%s is out of order", b.name.c_str());
    last = b.energy;
    for (const band::Line* line : { &b.line, &b.minorLine }) {
      if (line->notes.empty()) continue;
      CHECK(int(line->first.size()) == line->beats() + 1 && line->notes[0].at == 0);
      double at = 0;
      for (const auto& n : line->notes) { CHECK_MSG(double(n.at) >= at - 1e-6 && n.len > 0, "%s overlaps itself at %g", b.name.c_str(), double(n.at)); at = double(n.at + n.len); }
    }
  }
  for (const auto& p : band::progressions()) CHECK_MSG(p.bars(false) >= 1 && p.bars(true) >= 1 && p.bars(false) <= 12, "%s", p.name.c_str());
  for (const auto& s : band::styles()) CHECK(seen.insert("style " + s.name).second && s.bpm >= 50);
  CHECK(band::styles().size() >= 16);
}

TEST(band, swing_keeps_order_and_makes_triplets) {
  const band::Feel straight, triplet{ 2.0f / 3.0f, 0.5f };
  for (double x = 0; x < 3; x += 0.03125) CHECK_NEAR(straight.warp(x), x, 1e-9);
  CHECK_NEAR(triplet.warp(4.25), 4 + 1.0 / 3, 1e-6);
  CHECK_NEAR(triplet.warp(4.5), 4 + 2.0 / 3, 1e-6);
  for (const auto& b : band::beats()) {
    double was = -1;
    for (double x = 0; x < 2; x += 0.0625) { const double y = b.feel.warp(x); CHECK(y > was); was = y; }
  }
}

TEST(band, bass_stays_in_key_and_on_the_neck) {
  static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, natural[7] = { 0, 2, 3, 5, 7, 8, 10 };
  int lowest = 99, highest = 0;
  for (int key = 0; key < 12; key++)
    for (int minor = 0; minor < 2; minor++)
      for (const auto& p : band::progressions()) {
        const auto& ch = p.chords[minor];
        for (size_t c = 0; c < ch.size(); c += 2) {
          const band::Chord &now = ch[c], &next = ch[(c + 2) % ch.size()];
          for (const auto& b : band::basses())
            for (const auto& n : b.in(minor == 1).notes) {
              const int midi = band::noteFor(b, n, key, minor == 1, now, next);
              lowest = std::min(lowest, midi); highest = std::max(highest, midi);
              CHECK_MSG(midi >= band::kLowest && midi <= band::kHighest, "%s in key %d: note %d", b.name.c_str(), key, midi);
              if (n.kind || n.chroma) continue;            // approach notes and dead notes may leave the key
              const int up = ((midi - key - now.root) % 12 + 12) % 12, pc = ((midi - key) % 12 + 12) % 12;
              bool ok = up == 0 || up == (now.dim ? 6 : 7) || up == (now.minor ? 3 : 4) || ((now.seventh || (b.blues && !now.minor)) && up == 10);
              for (int k : minor ? natural : major) ok = ok || k == pc;
              CHECK_MSG(ok, "%s over %s in key %d %s: %d is a wrong note", b.name.c_str(), band::chordName(key, minor == 1, now).c_str(), key, minor ? "minor" : "major", midi);
              if (n.degree == 3) CHECK_MSG(up == (now.minor ? 3 : 4), "%s: the third of %s is off", b.name.c_str(), band::chordName(key, minor == 1, now).c_str());
            }
        }
      }
  CHECK(lowest == band::kLowest && highest > 48);
  CHECK(band::chordName(9, true, { 8, false, false, false }) == "F" && band::chordName(0, true, { 3, false, false, false }) == "Eb" && band::chordName(4, false, { 7, false, false, true }) == "B7");
}

TEST(band, hits_land_on_the_grid) {
  // the drum machine does not swing, hurry or drag: every eighth is on its sample
  for (double sr : { 44100.0, 48000.0, 96000.0 })
    for (float bpm : { 63.0f, 97.0f, 140.0f }) {
      Engine e;
      quietRig(e, sr);
      e.set("band.beat", float(beatNamed("Drum Machine"))); e.set("band.basson", 0); e.set("tempo.bpm", bpm);
      e.command("band", 2);
      const Audio y = run(e, 8 * 60.0 / double(bpm));
      int found = 0, first = 0;                            // the clock answers a tick after the button
      while (first < 1000 && y.l[size_t(first)] == 0) first++;
      CHECK(first <= 128);
      double worst = 0;
      for (int k = 1; k < 15; k++) {
        const double at = first + k * 30.0 / double(bpm) * sr;
        const int o = onset(y.l, int(at), int(0.012 * sr));
        if (o < 0) continue;
        found++;
        worst = std::max(worst, std::abs(o - at) * 1000 / sr);
      }
      CHECK_MSG(found >= 13 && worst < 0.1, "%.0f Hz, %.0f BPM: %d of 14 found, worst %.3f ms", sr, double(bpm), found, worst);
    }
  // a player is loose, but never by more than it takes to hear it as late
  for (const char* name : { "Garage", "Straight Rock", "Dub Soul", "Train" }) {
    Engine e;
    quietRig(e);
    const band::Beat& b = band::beats()[size_t(beatNamed(name))];
    e.set("band.beat", float(beatNamed(name))); e.set("band.basson", 0); e.set("tempo.bpm", 90);
    e.command("band", 2);
    const Audio y = run(e, 16 * 60.0 / 90);
    double sum = 0, worst = 0;
    int found = 0;
    for (int k = 1; k < 16; k++) {
      const double at = k * 60.0 / 90 * 48000;
      const int o = onset(y.l, int(at), 1200);
      if (o < 0) continue;
      found++; sum += (o - at) / 48; worst = std::max(worst, std::abs(o - at) / 48);
    }
    CHECK_MSG(found >= 12 && worst < 14 && std::abs(sum / found - double(b.lay) * 0.5) < 6, "%s: %d found, mean %.1f ms, worst %.1f ms", name, found, sum / std::max(1, found), worst);
  }
}

TEST(band, follows_a_host_tempo) {
  Engine e;
  quietRig(e);
  e.set("band.beat", float(beatNamed("Drum Machine"))); e.set("band.basson", 0); e.set("tempo.bpm", 200);
  e.setHostBpm(75);
  e.command("band", 2);
  const Audio y = run(e, 4);
  for (int k = 1; k < 8; k++) CHECK_NEAR(onset(y.l, k * 19200, 700), k * 19200, 34);
}

TEST(band, output_does_not_depend_on_buffer_size) {
  for (const char* style : { "Late Night", "Synth Pop", "Garage", "Slow Blues" }) {
    const band::Style* st = nullptr;
    for (const auto& s : band::styles()) if (s.name == style) st = &s;
    CHECK(st != nullptr);
    if (!st) continue;
    Audio ref;
    for (int block : { 64, 1, 17, 480, 2048 }) {
      Engine e;
      quietRig(e);
      e.set("band.beat", float(st->beat)); e.set("band.bass", float(st->bass)); e.set("band.prog", float(st->prog)); e.set("tempo.bpm", st->bpm * 1.37f); e.set("band.fill", 1);
      e.command("band", 2);
      const Audio y = run(e, 6, block);
      if (ref.l.empty()) { ref = y; CHECK(peak(y.l) > 0.05f); continue; }
      size_t bad = 0;
      for (size_t i = 0; i < y.l.size(); i++) bad += y.l[i] != ref.l[i] || y.r[i] != ref.r[i];
      CHECK_MSG(bad == 0, "%s: %d samples differ at block size %d", style, int(bad), block);
    }
  }
}

TEST(band, leaves_the_guitar_alone_when_stopped) {
  const Audio in = phrase("mixed", 48000, 2);
  Engine a, b;
  for (Engine* e : { &a, &b }) { e->setLooperSeconds(1); e->prepare(48000); PatchBank bank(*e); bank.loadFactory(); bank.apply(*e, bank.find("Glass")); e->reset(); }
  for (const char* id : { "band.beat", "band.bass", "band.kit", "band.tone", "band.drumlevel" }) b.set(id, 3);
  const Audio x = render(a, in), y = render(b, in);
  CHECK(x.l == y.l && x.r == y.r);
  // and once it has been stopped it is gone, to the last bit
  b.command("band", 2);
  render(b, in);
  b.command("band", 3);
  render(a, in);
  Audio xs = render(a, in), ys = render(b, in);
  xs.l.erase(xs.l.begin(), xs.l.begin() + 9600); ys.l.erase(ys.l.begin(), ys.l.begin() + 9600);
  CHECK(xs.l == ys.l);
}

TEST(band, patches_do_not_touch_it) {
  Engine e;
  PatchBank bank(e);
  bank.loadFactory();
  for (int i : bank.controlled()) CHECK_MSG(e.param(i).id.rfind("band.", 0) != 0, "%s is part of a patch", e.param(i).id.c_str());
  e.prepare(48000);
  e.set("tempo.count", 0); e.set("band.beat", 4); e.set("band.key", 7);
  e.command("band", 2);
  run(e, 0.5);
  bank.apply(e, bank.find("Reptilia"));
  run(e, 0.5);
  CHECK(e.get("band.beat") == 4 && e.get("band.key") == 7 && meterOf(e, "band", 0) == 2 && meterOf(e, "band", 3) == 4);
}

TEST(band, starts_after_the_count_in_and_silences_the_click) {
  Engine e;
  quietRig(e);
  e.set("tempo.count", 1); e.set("tempo.bpm", 120); e.set("tempo.click", 1);
  e.set("band.beat", float(beatNamed("Garage")));
  e.set("band.basson", 0);
  e.command("band", 1);
  Audio y = run(e, 2);
  CHECK(peak(y.l) > 0.1f && meterOf(e, "band", 0) >= 1);   // four clicks
  y = run(e, 2);
  CHECK(meterOf(e, "band", 0) == 2 && peak(y.l) > 0.05f);
  // with the drums and bass off nothing is left: the click is quiet
  e.set("band.drumson", 0);
  run(e, 1);
  CHECK(peak(run(e, 2).l) < 1e-4f);
  e.set("band.click", 1);
  run(e, 0.6);
  CHECK(peak(run(e, 1).l) > 0.1f);
  e.command("band", 1);
  run(e, 0.3);
  CHECK(meterOf(e, "band", 0) == 0 && meterOf(e, "tempo", 0) == 0);     // one Stop for both
  CHECK(peak(run(e, 1).l) == 0);
  // and the metronome on its own clicks as it always did
  e.command("tempo", 2);
  run(e, 2.1);
  CHECK(peak(run(e, 1).l) > 0.1f && meterOf(e, "band", 0) == 0);
}

TEST(band, joins_a_running_clock_on_the_bar_line) {
  Engine e;
  quietRig(e);
  e.set("tempo.bpm", 120); e.set("tempo.click", 0);
  e.set("band.beat", float(beatNamed("Drum Machine")));
  e.command("tempo", 2);
  run(e, 2.7);                                             // into the second bar
  e.command("band", 2);
  const Audio y = run(e, 2);
  CHECK(peak(y.l, 0, size_t(1.3 * 48000) - 720) == 0);
  CHECK(peak(y.l, size_t(1.3 * 48000) - 48, size_t(1.35 * 48000)) > 0.05f);
  e.command("tempo", 1);                                   // the metronome's own switch stops everything
  run(e, 0.5);
  CHECK(meterOf(e, "band", 0) == 0 && peak(run(e, 1).l) == 0);
  // stopping and starting in one breath works too
  e.command("band", 2); run(e, 1); e.command("band", 3); run(e, 0.02); e.command("band", 2);
  CHECK(peak(run(e, 1).l) > 0.05f && meterOf(e, "band", 0) == 2);
}

TEST(band, changes_land_on_the_bar_line) {
  Engine e;
  quietRig(e);
  e.set("tempo.bpm", 120); e.set("band.fill", 2);
  e.set("band.beat", 3); e.set("band.bass", 5);
  e.command("band", 2);
  run(e, 2.6);
  e.set("band.beat", 18); e.set("band.bass", 14); e.set("band.key", 2);
  bool filled = false;
  int at = -1;
  std::vector<float> l(32), r(32), z(32, 0.0f);
  for (int k = 0; k < 3000 && at < 0; k++) {
    const float* in[1] = { z.data() };
    float* out[2] = { l.data(), r.data() };
    e.process(in, 1, out, 2, 32);
    filled = filled || meterOf(e, "band", 7) > 0.5f;
    if (meterOf(e, "band", 3) == 18) at = int(2.6 * 48000) + k * 32;
  }
  CHECK(filled);
  CHECK_MSG(at > 0 && std::abs(at - 4 * 48000) < 900, "the new beat came in %d samples from the bar line", at - 4 * 48000);
  CHECK(meterOf(e, "band", 4) == 14);
}

TEST(band, slides_and_hammer_ons_find_the_string_sounding) {
  int joins = 0;
  for (const auto& b : band::basses())
    for (const band::Line* l : { &b.line, &b.minorLine })
      for (size_t i = 1; i < l->notes.size(); i++) {
        const band::Note &n = l->notes[i], &before = l->notes[i - 1];
        if (!n.join) continue;
        joins++;
        CHECK_MSG(before.tied && std::abs(before.at + before.len - n.at) < 1e-4, "%s lifts before the note at %g", b.name.c_str(), double(n.at));
      }
  CHECK(joins >= 4);
}

TEST(band, nothing_changes_before_the_bar_line) {
  // brushes, then a rock kit asked for on the first beat: until the bar line not a sample may differ
  const auto play = [](bool change) {
    Engine e;
    quietRig(e);
    e.set("tempo.bpm", 120); e.set("band.beat", float(beatNamed("Feather"))); e.set("band.prog", 0); e.set("band.key", 0); e.set("band.scale", 0);
    e.command("band", 2);
    Audio y = run(e, 0.4);
    const float before = meterOf(e, "band", 8);
    if (change) { e.set("band.beat", float(beatNamed("Rush"))); e.set("band.prog", 3); e.set("band.key", 5); e.set("band.scale", 1); }
    const Audio z = run(e, 1.5);                           // the bar ends at 2 s
    CHECK(meterOf(e, "band", 8) == before);
    y.l.insert(y.l.end(), z.l.begin(), z.l.end());
    run(e, 0.3);
    CHECK(meterOf(e, "band", 8) == (change ? (3 * 12 + 5) * 2 + 1 : 0));
    return y;
  };
  const Audio a = play(false), b = play(true);
  float d = 0;
  for (size_t i = 0; i < a.l.size(); i++) d = std::max(d, std::abs(a.l[i] - b.l[i]));
  CHECK_MSG(d == 0 && peak(a.l) > 0.01f, "differs by %g", double(d));
}

TEST(band, a_stop_in_a_fill_leaves_nothing_for_the_next_start) {
  const auto start = [](double stop) {
    Engine e;
    quietRig(e);
    e.set("tempo.bpm", 120); e.set("band.fill", 1); e.set("band.beat", float(beatNamed("Straight Rock")));
    e.command("band", 2);
    run(e, stop);
    CHECK(meterOf(e, "band", 7) == (stop > 7 ? 1 : 0));
    e.command("band", 3);
    run(e, 1);
    CHECK(meterOf(e, "band", 7) == 0);
    e.command("band", 2);
    return run(e, 0.45);
  };
  const double plain = rms(start(3.4).l), fill = rms(start(7.4).l);      // 7.4 s: the last beats of bar four
  CHECK_MSG(std::abs(plain - fill) < 0.1, "%.1f dB after a bar, %.1f dB after a fill", plain, fill);
}

TEST(band, a_loop_recorded_over_it_is_in_time) {
  Engine e;
  quietRig(e);
  e.set("tempo.bpm", 120); e.set("looper.sync", 1);
  e.command("band", 2);
  run(e, 2.5);
  e.command("looper", 1);
  run(e, 1.6);                                             // the bar line at 4 s
  CHECK(meterOf(e, "looper", 0) == 2);
  run(e, 3.7);
  e.command("looper", 1);
  run(e, 0.5);
  CHECK(meterOf(e, "looper", 0) == 3);
  CHECK_NEAR(meterOf(e, "looper", 2), 4.0, 1e-3);          // two bars
  CHECK(meterOf(e, "band", 0) == 2);
  e.command("band", 3);
  run(e, 0.5);
  CHECK(meterOf(e, "looper", 0) == 3 && meterOf(e, "band", 0) == 0);    // the loop plays on
}

TEST(band, odd_bars_and_every_setting_stay_sane) {
  for (int beats : { 1, 2, 3, 5, 7, 12 }) {
    Engine e;
    quietRig(e);
    e.set("tempo.beats", float(beats)); e.set("tempo.bpm", 300); e.set("band.fill", 1); e.set("band.beat", float(beats)); e.set("band.bass", float(beats * 2 - 1));
    e.command("band", 2);
    const Audio y = run(e, 6);
    CHECK_MSG(allFinite(y) && peak(y.l) > 0.05f && peak(y.l) <= 0.95f, "%d beats per bar", beats);
  }
  Engine e;
  quietRig(e);
  Rng rng(5);
  e.command("band", 2);
  for (int k = 0; k < 120; k++) {
    for (int i = 0; i < e.numParams(); i++)
      if (e.param(i).id.rfind("band.", 0) == 0 && rng.uni() < 0.3f) e.set(i, fromNorm(*e.param(i).def, rng.uni()));
    if (rng.uni() < 0.2f) e.set("tempo.bpm", 30 + 270 * rng.uni());
    if (rng.uni() < 0.2f) e.command("band", 1 + int(rng.uni() * 3));
    const Audio y = run(e, 0.11);
    CHECK(allFinite(y) && peak(y.l) <= 0.95f);
  }
  CHECK(e.perf().faults.load() == 0);
}

TEST(band, plays_on_after_a_bad_input_sample) {
  Engine e;
  quietRig(e);
  e.command("band", 2);
  Audio in;
  in.l.assign(48000, 0.0f);
  render(e, in);
  e.set("drive.on", 1);
  in.l[500] = 1e30f;
  render(e, in);
  CHECK(e.perf().faults.load() >= 1 || peak(render(e, in).l) > 0);
  CHECK(meterOf(e, "band", 0) == 2);
}

TEST(band, starts_stops_and_mutes_without_clicks) {
  // bass only, held notes: any step in the waveform stands out from the note itself
  for (const char* tone : { "FLATS", "FINGER", "PICK", "SYNTH", "FUZZ" }) {
    Engine e;
    quietRig(e);
    e.set("band.drumson", 0); e.set("band.bass", float(bassNamed("Long Notes"))); e.set("band.prog", 0); e.set("tempo.bpm", 60);
    e.set("band.tone", float(optionIndex(*e.param(e.paramIndex("band.tone")).def, tone)));
    e.command("band", 2);
    const auto edges = [](const Audio& a) { float m = 0; for (size_t i = 2; i < a.l.size(); i++) m = std::max(m, std::abs(a.l[i] - 2 * a.l[i - 1] + a.l[i - 2])); return m; };
    run(e, 0.5);
    const float playing = edges(run(e, 1));
    e.set("band.basson", 0);
    const float muting = edges(run(e, 0.3));
    e.set("band.basson", 1);
    run(e, 3);
    e.command("band", 3);
    const Audio y = run(e, 0.5);
    CHECK_MSG(muting < 1.5f * playing + 2e-4f, "%s: muting clicks (%g against %g)", tone, double(muting), double(playing));
    CHECK_MSG(edges(y) < 1.5f * playing + 2e-4f, "%s: stopping clicks (%g against %g)", tone, double(edges(y)), double(playing));
    CHECK(peak(y.l, 9600) == 0);
  }
}

TEST(band, chords_change_on_the_bar) {
  // the notes are read back from the sound: root eighths over I V vi IV in G
  Engine e;
  quietRig(e);
  e.set("band.drumson", 0); e.set("band.bass", float(bassNamed("Root Eighths"))); e.set("band.key", 7); e.set("band.scale", 0); e.set("tempo.bpm", 120);
  int pop = -1;
  for (size_t i = 0; i < band::progressions().size(); i++) if (band::progressions()[i].name == "Pop") pop = int(i);
  e.set("band.prog", float(pop));
  e.command("band", 2);
  const Audio y = run(e, 16.1);
  static const int want[8] = { 31, 38, 28, 36, 31, 38, 28, 36 };     // G D E C, all on the lowest strings
  for (int bar = 0; bar < 8; bar++)
    for (double at : { 0.05, 1.55 }) {                     // the first and the last beat of the bar
      const size_t from = size_t((bar * 2.0 + at) * 48000);
      double best = -1, found = 0;
      for (int midi = 26; midi <= 50; midi++) {
        const double period = 48000 / (440 * std::pow(2.0, (midi - 69) / 12.0));
        double s = 0, a = 0, b = 0;
        for (size_t i = 0; i < 6000; i++) { const double p = double(y.l[from + i]), q = double(y.l[from + i + size_t(period + 0.5)]); s += p * q; a += p * p; b += q * q; }
        const double m = s / std::sqrt(a * b + 1e-12) - 0.0005 * midi;
        if (m > best + 0.02) { best = m; found = midi; }
      }
      const int octaves = int(std::abs(found - want[bar])) % 12;
      CHECK_MSG(octaves == 0, "bar %d plays %d, want %d", bar + 1, int(found), want[bar]);
    }
}

TEST(band, bass_is_in_tune) {
  const double sr = 48000;
  for (int tone = 0; tone < band::kTones; tone++)
    for (int midi = band::kLowest; midi <= band::kHighest; midi += 3) {
      band::BassVoice v;
      v.prepare(sr);
      v.setTone(tone);
      v.play(midi, 0.8f, 0, false, 9);
      std::vector<float> x(size_t(sr * 1.5), 0.0f);
      v.render(x.data(), int(x.size()), 1);
      x.erase(x.begin(), x.begin() + 9600);
      // the period that makes the note repeat itself best, to a fraction of a sample
      const double want = sr / (440 * std::pow(2.0, (midi - 69) / 12.0));
      const auto match = [&](int lag) { double s = 0; for (size_t i = 0; i < 40000; i++) s += double(x[i]) * double(x[i + size_t(lag)]); return s; };
      const int many = 6;                                  // over six periods, for precision
      int best = int(want * many);
      for (int lag = int(want * many * 0.985); lag < int(want * many * 1.015) + 2; lag++) if (match(lag) > match(best)) best = lag;
      const double a = match(best - 1), b = match(best), c = match(best + 1), lag = best + 0.5 * (a - c) / (a - 2 * b + c);
      const double cents = 1200 * std::log2(want * many / lag);
      CHECK_MSG(std::abs(cents) < 4, "%s, note %d: %.1f cents", band::toneName(tone), midi, cents);
    }
}

TEST(band, beats_and_basslines_are_equally_loud) {
  Engine e;
  quietRig(e);
  e.set("band.prog", 0);
  e.set("band.basson", 0);
  for (size_t b = 0; b < band::beats().size(); b++) {
    e.reset();
    e.set("band.beat", float(b)); e.set("tempo.bpm", band::beats()[b].bpm);
    e.command("band", 2);
    const double l = loudness(run(e, 16 * 60.0 / double(band::beats()[b].bpm)));
    CHECK_MSG(std::abs(l - kDrumTarget) < 1.0, "%s is at %.1f LUFS (gx band --calibrate)", band::beats()[b].name.c_str(), l);
  }
  e.set("band.basson", 1); e.set("band.drumson", 0); e.set("tempo.bpm", 110); e.set("band.key", 4);
  for (size_t b = 0; b < band::basses().size(); b++) {
    e.reset();
    e.set("band.bass", float(b));
    e.command("band", 2);
    const double l = loudness(run(e, 8 * 60.0 / 110));
    CHECK_MSG(std::abs(l - kBassTarget) < 2.0, "%s is at %.1f LUFS (gx band --calibrate)", band::basses()[b].name.c_str(), l);
  }
}

TEST(band, a_ride_rings_on_both_sides) {
  const auto tables = band::NoiseTables::get(48000);
  for (int k = 0; k < band::kKits; k++)
    for (int i : { int(band::Ride), int(band::Bell) }) {
      const band::Spec& s = band::kitSpec(k).inst[size_t(i)];
      if (!s.wide || s.tone[0].hz <= 0) continue;             // the drum machine's ride is all noise
      std::vector<float> l(24000, 0.0f), r = l, room = l;
      band::DrumVoice v;
      v.strike(s, i, 1, 0.5f, *tables, 3);
      v.render(l.data(), r.data(), room.data(), int(l.size()));
      const double pan = (double(s.pan) + 1) * kPi / 4, want = 20 * std::log10(std::tan(pan));
      const double got = bandDb(r, double(s.tone[0].hz), 48000, 0.05) - bandDb(l, double(s.tone[0].hz), 48000, 0.05);
      CHECK_MSG(std::abs(got - want) < 3, "%s / %d: right %.1f dB against left, want %.1f", band::kitName(k), i, got, want);
    }
}

TEST(band, every_drum_speaks_and_dies_away) {
  const auto tables = band::NoiseTables::get(48000);
  for (int k = 0; k < band::kKits; k++)
    for (int i = 0; i < band::kInsts; i++) {
      std::vector<float> l(48000 * 5, 0.0f), r = l, room = l;
      band::DrumVoice v;
      v.strike(band::kitSpec(k).inst[size_t(i)], i, 1, 0.5f, *tables, 3);
      v.render(l.data(), r.data(), room.data(), int(l.size()));
      const float loud = std::max(peak(l), peak(r));
      CHECK_MSG(loud > 0.01f && loud < 2 && !v.active() && peak(l, 48000 * 4) < 2e-3f, "%s / %d: peak %g", band::kitName(k), i, double(loud));
      std::vector<float> sl(4800, 0.0f), sr = sl, sroom = sl;
      v.strike(band::kitSpec(k).inst[size_t(i)], i, 0.3f, 0.5f, *tables, 3);
      v.render(sl.data(), sr.data(), sroom.data(), 4800);
      CHECK(peak(sl) < 0.5f * loud);                       // and a soft stroke is soft
    }
}
