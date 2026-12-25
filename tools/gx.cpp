// gx: the offline companion to the app. Renders audio through the same engine, measures speed and
// loudness, and regenerates the calibration data the build embeds.
//
//   gx info                               modules, parameters, presets, patches
//   gx render  [--patch NAME] [--scene b] [--in FILE.wav | --notes FILE.txt | --phrase KIND] [--out FILE.wav]
//              [--set module.key=value ...] [--sr 48000] [--block 64] [--tail 2] [--seconds 6]
//              --notes plays a transcription on the built-in string model: one note per line,
//              "start seconds  length seconds  MIDI note  velocity 0..1" (see docs/reference-audio.md)
//   gx show    --patch NAME [--scene b]    every value a patch sets, presets resolved, as module.key=value
//   gx listen  --in FILE.wav [--frames]    notes, chords, key and progression heard in a recording of a clean
//              guitar (a take's dry file); --frames: what was heard at every moment, one line each
//   gx bench   [--sr 48000] [--block 64] [--seconds 10] [--out FILE.json]
//   gx level   [--target LUFS]            loudness of every patch against the target
//   gx calibrate-amp [--out FILE.inc]     loudness compensation table for the amp's gain knob
//   gx latency                            samples of delay each module adds when enabled
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include "analysis.h"
#include "core/math.h"
#include "engine.h"
#include "listener.h"
#include "offline.h"
#include "patches.h"
#include "tuner.h"

using namespace gx;

namespace {

struct Args {
  std::string cmd;
  std::map<std::string, std::string> opt;
  std::vector<std::string> sets;
  bool has(const char* k) const { return opt.count(k) > 0; }
  std::string str(const char* k, const char* def = "") const { auto it = opt.find(k); return it == opt.end() ? def : it->second; }
  double num(const char* k, double def) const { auto it = opt.find(k); return it == opt.end() ? def : std::atof(it->second.c_str()); }
};

Args parse(int argc, char** argv) {
  Args a;
  if (argc > 1) a.cmd = argv[1];
  for (int i = 2; i < argc; i++) {
    std::string k = argv[i];
    if (k.rfind("--", 0) != 0) continue;
    k = k.substr(2);
    std::string v = (i + 1 < argc && std::strncmp(argv[i + 1], "--", 2) != 0) ? argv[++i] : "1";
    if (k == "set") a.sets.push_back(v);
    else a.opt[k] = v;
  }
  return a;
}

bool applySet(Engine& e, const std::string& s) {
  const size_t eq = s.find('=');
  if (eq == std::string::npos) return false;
  const std::string id = s.substr(0, eq), val = s.substr(eq + 1);
  const int i = e.paramIndex(id);
  if (i < 0) { std::fprintf(stderr, "no parameter %s\n", id.c_str()); return false; }
  const ParamDef* d = e.param(i).def;
  float v = float(std::atof(val.c_str()));
  if (d && d->isChoice()) {
    const int o = optionIndex(*d, val);
    if (o >= 0) v = float(o);
  }
  e.set(i, d ? fit(*d, v) : (v != 0 ? 1.0f : 0.0f));
  return true;
}

// A transcribed part played on the string model: what the reference phrases are made of, but with
// the notes of a real recording, so a patch can be measured playing the same part as the record.
Audio fromNotes(const std::string& path, double sr) {
  std::ifstream f(path);
  if (!f) { std::fprintf(stderr, "cannot read %s\n", path.c_str()); std::exit(2); }
  struct Note { double at, len; int midi; float vel; };
  std::vector<Note> notes;
  double end = 0;
  for (std::string line; std::getline(f, line);) {
    Note n{};
    if (line.empty() || line[0] == '#' || std::sscanf(line.c_str(), "%lf %lf %d %f", &n.at, &n.len, &n.midi, &n.vel) != 4) continue;
    if (n.at < 0 || n.len <= 0 || n.midi < 28 || n.midi > 96) continue;
    notes.push_back(n);
    end = std::max(end, n.at + n.len);
  }
  Audio a;
  a.sr = sr;
  a.l.assign(size_t((end + 0.05) * sr), 0.0f);
  const int fade = int(0.012 * sr);                       // a finger coming down on the string, not a cut
  unsigned seed = 1;
  for (const Note& n : notes) {
    std::vector<float> s = pluck(440.0 * std::pow(2.0, (n.midi - 69) / 12.0), n.len + 0.012, sr, clamp(n.vel, 0.2f, 1.0f), 0.6f, 0, seed++);
    const int k = int(s.size());
    for (int i = 0; i < fade && i < k; i++) s[size_t(k - 1 - i)] *= float(i) / float(fade);
    const size_t o = size_t(n.at * sr);
    for (size_t i = 0; i < s.size() && o + i < a.l.size(); i++) a.l[o + i] += s[i];
  }
  float pk = 1e-9f;
  for (float v : a.l) pk = std::max(pk, std::abs(v));
  for (float& v : a.l) v *= 0.25f / pk;                   // the level of the reference phrases
  return a;
}

Audio input(const Args& a, double sr) {
  Audio in;
  if (a.has("notes")) return fromNotes(a.str("notes"), sr);
  if (a.has("in")) {
    std::string err;
    if (!readWav(a.str("in"), in, &err)) { std::fprintf(stderr, "%s: %s\n", a.str("in").c_str(), err.c_str()); std::exit(2); }
    return in;
  }
  return phrase(a.str("phrase", "mixed"), sr, a.num("seconds", 6));
}

int cmdInfo() {
  Engine e;
  PatchBank bank(e);
  std::string err;
  if (!bank.loadFactory(&err)) std::fprintf(stderr, "factory patches: %s\n", err.c_str());
  for (int s = 0; s < e.numSlots(); s++) {
    const ModuleInfo& m = *e.slot(s).info;
    std::printf("%-8s %-8s order %3d %s%s%s\n", m.id.c_str(), m.name.c_str(), m.order, m.stereo ? "stereo " : "mono ", m.tails ? "tails " : "", m.defaultOn ? "on" : "");
    for (const ParamDef& p : m.params) {
      std::printf("    %-8s %-8s ", p.key.c_str(), p.label.c_str());
      if (p.isChoice()) { for (const auto& o : p.opts) std::printf("%s ", o.c_str()); std::printf("\n"); }
      else std::printf("%g .. %g  default %s\n", double(p.min), double(p.max), show(p, p.def).c_str());
    }
    for (const auto& pr : m.presets) {
      std::printf("    [%s]", pr.name.c_str());
      const std::vector<float> v = m.presetValues(pr);
      for (size_t k = 0; k < v.size(); k++) std::printf(" %s=%s", m.params[k].key.c_str(), show(m.params[k], v[k], v.data()).c_str());
      std::printf("\n");
    }
  }
  std::printf("\n%d patches\n", bank.size());
  for (int i = 0; i < bank.size(); i++) {
    const Patch& p = bank.at(i);
    std::printf("  %-14s %-28s %s%s\n", p.bank.c_str(), p.name.c_str(), p.hasB ? "A/B  " : "     ", p.warnings.c_str());
  }
  return 0;
}

// The patches a command works on: the built-in bank, or --bank <file> to try out an edited
// patches file without rebuilding.
bool loadBank(const Args& a, PatchBank& bank) {
  std::string err;
  bool ok;
  if (a.has("bank")) {
    std::ifstream f(a.str("bank"), std::ios::binary);
    if (!f) { std::fprintf(stderr, "cannot read %s\n", a.str("bank").c_str()); return false; }
    std::stringstream ss; ss << f.rdbuf();
    ok = bank.addJson(ss.str(), false, &err);
  } else ok = bank.loadFactory(&err);
  if (!ok) std::fprintf(stderr, "patches: %s\n", err.c_str());
  for (int i = 0; i < bank.size(); i++)
    if (!bank.at(i).warnings.empty()) std::fprintf(stderr, "%s: %s\n", bank.at(i).name.c_str(), bank.at(i).warnings.c_str());
  return ok;
}

// What a patch comes to once its presets are resolved: the form --set takes, one value per line.
int cmdShow(const Args& a) {
  Engine e;
  PatchBank bank(e);
  if (!loadBank(a, bank)) return 2;
  const int i = bank.find(a.str("patch"));
  if (i < 0) { std::fprintf(stderr, "no patch \"%s\"\n", a.str("patch").c_str()); return 2; }
  bank.apply(e, i, a.str("scene") == "b");
  for (int k : bank.controlled()) {
    const Engine::ParamRef& r = e.param(k);
    const Engine::Slot& sl = e.slot(r.slot);
    const bool on = sl.on < 0 || e.get(sl.on) > 0.5f;
    if (r.index >= 0 && !on) continue;                    // a module that is off: its values do not matter
    std::printf("%s=%g\n", r.id.c_str(), double(e.get(k)));
  }
  return 0;
}

int cmdRender(const Args& a) {
  Engine e;
  e.setLooperSeconds(1);
  const double sr = a.num("sr", 48000);
  PatchBank bank(e);
  if (!loadBank(a, bank)) return 2;
  if (a.has("patch")) {
    const int i = bank.find(a.str("patch"));
    if (i < 0) { std::fprintf(stderr, "no patch \"%s\"\n", a.str("patch").c_str()); return 2; }
    bank.apply(e, i, a.str("scene") == "b");
  }
  for (const auto& s : a.sets) applySet(e, s);
  Audio in = input(a, sr);
  e.prepare(in.sr);
  const Audio out = render(e, in, int(a.num("block", 64)), a.num("tail", 2));
  const Fingerprint f = fingerprint(out);
  std::printf("in %.1f LUFS  out %.1f LUFS  peak %.1f dB  crest %.1f dB  width %.2f  latency %d samples\n", loudness(in), f.lufs, f.peak, f.crest, f.width, e.latencySamples());
  std::printf("bands 63..8k:");
  for (double b : f.bands) std::printf(" %5.1f", b);
  std::printf("\n");
  if (a.has("out") && !writeWav(a.str("out"), out, int(a.num("bits", 24)))) { std::fprintf(stderr, "cannot write %s\n", a.str("out").c_str()); return 2; }
  return 0;
}

// What the Listen page would have shown. Lines: K when the key changes, L when the progression does,
// E for each thing heard and, last, the most likely keys. --frames: F time name, nothing else.
// (A5 is a note or a chord: hence the word before it.)
int cmdListen(const Args& a) {
  Audio in;
  std::string err;
  if (!readWav(a.str("in"), in, &err)) { std::fprintf(stderr, "%s: %s\n", a.str("in").c_str(), err.c_str()); return 2; }
  if (in.stereo()) for (size_t i = 0; i < in.l.size(); i++) in.l[i] = 0.5f * (in.l[i] + in.r[i]);
  const auto name = [](const Heard& h, const Key& k) {
    if (h.kind == Heard::Kind::Note) return "note " + Tuner::noteName(h.note);
    if (h.kind == Heard::Kind::Pair) return "pair " + Tuner::noteName(h.note) + " " + Tuner::noteName(h.second);
    return h.kind == Heard::Kind::Chord ? "chord " + chordName(h, k) : std::string("-");
  };
  Listener l;
  l.prepare(in.sr);
  Key key;
  std::string loop;
  std::vector<Event> all;
  const int step = std::max(1, int(in.sr / 100));
  for (int at = 0; at + step <= in.frames(); at += step) {
    l.process(in.l.data() + at, step);
    const Listening& s = l.state();
    const double t = double(at + step) / in.sr;
    if (a.has("frames")) { std::printf("F %.2f %s\n", t, s.ringing ? name(s.now, {}).c_str() : "."); continue; }
    if (!(s.key == key)) { key = s.key; std::printf("K %.1f %s %.2f\n", t, keyName(key).c_str(), double(s.confidence)); }
    std::string now;
    for (const Heard& h : s.loop) now += " " + (key.known() ? roman(h, key) : chordName(h));
    if (now != loop) { loop = now; std::printf("L %.1f%s\n", t, loop.empty() ? " -" : loop.c_str()); }
    if (s.recent.empty()) continue;
    while (!all.empty() && all.back().id > s.recent.front().id && std::none_of(s.recent.begin(), s.recent.end(), [&](const Event& e) { return e.id == all.back().id; })) all.pop_back();   // thought better of
    for (const Event& e : s.recent) {
      const auto it = std::find_if(all.rbegin(), all.rend(), [&](const Event& x) { return x.id == e.id; });
      if (it == all.rend()) all.push_back(e); else *it = e;
    }
  }
  if (a.has("frames")) return 0;
  for (const Event& e : all) std::printf("E %.2f %.2f %s %s\n", e.at, e.length, name(e.what, key).c_str(), roman(e.what, key).c_str());
  auto odds = l.keys().odds();
  std::printf("likely");
  for (int i = 0; i < 4; i++) {
    const auto b = std::max_element(odds.begin(), odds.end());
    const int k = int(b - odds.begin());
    std::printf("  %s %.2f", keyName({ k / 2, k % 2 == 1 }).c_str(), *b);
    *b = -1;
  }
  std::printf("\n");
  return 0;
}

int cmdBench(const Args& a) {
  using clock = std::chrono::steady_clock;
  const double sr = a.num("sr", 48000), seconds = a.num("seconds", 10);
  const int block = int(a.num("block", 64));
  Engine e;
  e.setLooperSeconds(1);
  PatchBank bank(e);
  bank.loadFactory();
  e.prepare(sr);
  const Audio in = phrase("mixed", sr, seconds);
  const double budgetUs = block * 1e6 / sr;

  struct Row { std::string name; double us, worst, load, xrt; };
  std::vector<Row> rows;
  std::vector<double> modUs(size_t(e.numSlots()), 0.0);
  std::vector<int> modN(size_t(e.numSlots()), 0);
  const size_t bn = size_t(block);
  std::vector<float> a0(bn), b0(bn), o0(bn), o1(bn);

  for (int p = 0; p < bank.size(); p++) {
    for (int scene = 0; scene < (bank.at(p).hasB ? 2 : 1); scene++) {
      bank.apply(e, p, scene == 1);
      e.reset();
      double total = 0, worst = 0;
      int blocks = 0;
      for (int pass = 0; pass < 2; pass++) {
        e.setProfiling(pass == 1);
        e.reset();
        for (int at = 0; at + block <= in.frames(); at += block) {
          std::memcpy(a0.data(), in.l.data() + at, sizeof(float) * size_t(block));
          std::memcpy(b0.data(), in.l.data() + at, sizeof(float) * size_t(block));
          const float* ins[2] = { a0.data(), b0.data() };
          float* outs[2] = { o0.data(), o1.data() };
          const auto t0 = clock::now();
          e.process(ins, 2, outs, 2, block);
          const double us = std::chrono::duration<double, std::micro>(clock::now() - t0).count();
          if (pass == 0) { total += us; worst = std::max(worst, us); blocks++; }
        }
        if (pass == 1)
          for (int s = 0; s < e.numSlots(); s++) {
            const float us = e.perf().moduleUs[s].load();
            const Engine::Slot& sl = e.slot(s);
            const bool on = sl.on < 0 || e.get(sl.on) > 0.5f;
            if (on) { modUs[size_t(s)] += us; modN[size_t(s)]++; }
          }
      }
      e.setProfiling(false);
      const double mean = total / blocks;
      rows.push_back({ bank.at(p).name + (scene ? " (B)" : ""), mean, worst, mean / budgetUs, budgetUs / mean });
    }
  }

  std::printf("%.0f Hz, %d-sample blocks (%.0f us budget)\n\n", sr, block, budgetUs);
  std::printf("%-34s %9s %9s %7s %8s\n", "patch", "mean us", "worst us", "load", "x realtime");
  double worstLoad = 0, sumLoad = 0;
  std::string worstName;
  for (const Row& r : rows) {
    std::printf("%-34s %9.1f %9.1f %6.1f%% %8.0f\n", r.name.c_str(), r.us, r.worst, r.load * 100, r.xrt);
    sumLoad += r.load;
    if (r.load > worstLoad) { worstLoad = r.load; worstName = r.name; }
  }
  std::printf("\nper module, when enabled (us per block)\n");
  for (int s = 0; s < e.numSlots(); s++)
    if (modN[size_t(s)]) std::printf("  %-8s %7.2f\n", e.slot(s).info->id.c_str(), modUs[size_t(s)] / modN[size_t(s)]);
  std::printf("\nmean load %.1f%%, heaviest patch %s at %.1f%%\n", sumLoad / double(rows.size()) * 100, worstName.c_str(), worstLoad * 100);

  if (a.has("out")) {
    json::Value root = json::Value::object();
    root.set("sampleRate", sr);
    root.set("block", block);
    root.set("budgetUs", budgetUs);
    root.set("meanLoad", sumLoad / double(rows.size()));
    root.set("worstLoad", worstLoad);
    root.set("worstPatch", worstName);
    json::Value mods = json::Value::object();
    for (int s = 0; s < e.numSlots(); s++)
      if (modN[size_t(s)]) mods.set(e.slot(s).info->id, std::round(modUs[size_t(s)] / modN[size_t(s)] * 100) / 100);
    root.set("moduleUs", std::move(mods));
    json::Value list = json::Value::array();
    for (const Row& r : rows) {
      json::Value j = json::Value::object();
      j.set("patch", r.name);
      j.set("meanUs", std::round(r.us * 10) / 10);
      j.set("worstUs", std::round(r.worst * 10) / 10);
      j.set("load", std::round(r.load * 10000) / 10000);
      list.push(std::move(j));
    }
    root.set("patches", std::move(list));
    const std::string text = json::dump(root, 2, 2);
    if (std::FILE* f = std::fopen(a.str("out").c_str(), "wb")) { std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); }
    else { std::fprintf(stderr, "cannot write %s\n", a.str("out").c_str()); return 2; }
  }
  return 0;
}

// Loudness of each patch on the reference phrase. Prints the trim that would bring it to target.
int cmdLevel(const Args& a) {
  const double sr = 48000, target = a.num("target", -18.0);
  Engine e;
  e.setLooperSeconds(1);
  PatchBank bank(e);
  if (!loadBank(a, bank)) return 2;
  e.prepare(sr);
  e.set("out.vol", 0);
  const std::string kind = a.str("phrase", "mixed");
  const Audio in = phrase(kind, sr, 6);
  const int trim = e.paramIndex("out.trim");
  std::printf("# name\tscene\tlevel\tlufs\tpeak\tsuggested\tcrest\twidth\tbands 63 Hz..8 kHz\n");
  for (int p = 0; p < bank.size(); p++) {
    for (int scene = 0; scene < (bank.at(p).hasB ? 2 : 1); scene++) {
      bank.apply(e, p, scene == 1);
      const float cur = e.get(trim);
      e.reset();
      const Audio out = render(e, in, 64, 0);
      const Fingerprint f = fingerprint(out);
      const double want = clamp(double(cur) + target - f.lufs, -18.0, 18.0);
      std::printf("%s\t%c\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.2f\t", bank.at(p).name.c_str(), scene ? 'b' : 'a', double(cur), f.lufs, f.peak, std::round(want * 2) / 2, f.crest, f.width);
      for (double b : f.bands) std::printf(" %.1f", b);
      std::printf("\n");
    }
  }
  return 0;
}

// The amp's loudness against its gain knob, through its own default cabinet. The table is what
// would make every setting as loud as the dry guitar through that cabinet.
int cmdCalibrateAmp(const Args& a) {
  const double sr = 48000;
  const Audio in = phrase("mixed", sr, 6);
  auto cab = makeModule("cab");
  const Audio ref = runModule(*cab, {}, in);
  const double target = loudness(ref) + a.num("offset", 3);
  auto amp = makeModule("amp");
  const ModuleInfo& inf = amp->info();
  const int models = int(inf.params[0].opts.size());
  std::string text = "// Written by `gx calibrate-amp`. One row per amp model, 13 gain settings from 0 to 1, in dB.\n";
  for (int m = 0; m < models; m++) {
    text += "  {";
    for (int g = 0; g < 13; g++) {
      std::vector<float> p = inf.defaults();
      p[0] = float(m);
      p[1] = float(g) / 12.0f;
      auto fresh = makeModule("amp");
      fresh->command(100, 1);
      Audio y = runModule(*fresh, p, in);
      auto c = makeModule("cab");
      y = runModule(*c, {}, y);
      const double have = loudness(y);
      char b[32];
      std::snprintf(b, sizeof b, " %.2ff%s", target - have, g < 12 ? "," : "");
      text += b;
    }
    text += " },\n";
  }
  std::fputs(text.c_str(), stdout);
  if (a.has("out")) {
    if (std::FILE* f = std::fopen(a.str("out").c_str(), "wb")) { std::fwrite(text.data(), 1, text.size(), f); std::fclose(f); }
    else return 2;
  }
  return 0;
}

int cmdLatency() {
  Engine e;
  e.setLooperSeconds(1);
  for (int s = 0; s < e.numSlots(); s++) {
    const int lat = e.module(s).latency();
    if (lat) std::printf("%-8s %d samples\n", e.slot(s).info->id.c_str(), lat);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  const Args a = parse(argc, argv);
  if (a.cmd == "info") return cmdInfo();
  if (a.cmd == "render") return cmdRender(a);
  if (a.cmd == "show") return cmdShow(a);
  if (a.cmd == "listen") return cmdListen(a);
  if (a.cmd == "bench") return cmdBench(a);
  if (a.cmd == "level") return cmdLevel(a);
  if (a.cmd == "calibrate-amp") return cmdCalibrateAmp(a);
  if (a.cmd == "latency") return cmdLatency();
  std::fprintf(stderr, "usage: gx info | render | show | listen | bench | level | calibrate-amp | latency   (see tools/gx.cpp)\n");
  return 1;
}
