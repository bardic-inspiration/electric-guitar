// The factory patches: they load cleanly, sit at one loudness, and keep sounding the way they did.
#include <fstream>
#include <map>
#include <sstream>
#include "core/limiter.h"
#include "patches.h"
#include "util.h"

using namespace gx;
using namespace gxt;

namespace {
constexpr double kTargetLufs = -18.0;     // at master volume 0 dB, on the reference phrase

struct Rendered { std::string key; Fingerprint f; };

// every patch and scene, rendered once and shared by the tests below
const std::vector<Rendered>& renders() {
  static const std::vector<Rendered> all = [] {
    std::vector<Rendered> out;
    Engine e;
    e.setLooperSeconds(1);
    e.prepare(48000);
    PatchBank bank(e);
    bank.loadFactory();
    const Audio in = phrase("mixed", 48000, 6);
    for (int p = 0; p < bank.size(); p++)
      for (int scene = 0; scene < (bank.at(p).hasB ? 2 : 1); scene++) {
        e.resetParams();
        bank.apply(e, p, scene == 1);
        e.set("out.vol", 0);
        e.reset();
        out.push_back({ bank.at(p).name + (scene ? " #B" : ""), fingerprint(render(e, in, 64)) });
      }
    return out;
  }();
  return all;
}
}  // namespace

TEST(patches, factory_bank_loads_without_complaints) {
  Engine e;
  PatchBank bank(e);
  std::string err;
  CHECK_MSG(bank.loadFactory(&err), "%s", err.c_str());
  CHECK(bank.size() >= 60);
  std::map<std::string, int> names;
  for (int i = 0; i < bank.size(); i++) {
    const Patch& p = bank.at(i);
    CHECK_MSG(p.warnings.empty(), "%s: %s", p.name.c_str(), p.warnings.c_str());
    CHECK_MSG(++names[p.name] == 1, "duplicate patch name %s", p.name.c_str());
    CHECK(!p.bank.empty() && !p.user);
    CHECK(p.a.size() == bank.controlled().size());
  }
  // the thirteen patches of the web version are all here, under the same names
  for (const char* n : { "Clean", "Sparkle", "Blues", "Crunch", "Classic Rock", "High Gain", "Lead", "Fuzz", "Funk", "Surf", "Ambient", "Shoegaze", "Dry" })
    CHECK_MSG(bank.find(n) >= 0, "missing %s", n);
  CHECK(bank.banks().size() >= 10);
}

TEST(patches, settings_resolve_as_documented) {
  Engine e;
  PatchBank bank(e);
  const char* text = R"({ "patches": [
    { "name": "T1", "level": -2.5, "fx": { "drive": ["Fuzz", { "gain": 0.9, "mode": "rat" }], "cab": "Vintage", "delay": { "time": 123, "sync": "1/8." }, "comp": true },
      "b": { "drive": false, "delay": { "mix": 0.6 }, "reverb": "Hall" } },
    { "name": "T2", "fx": { "drive": "No Such", "nope": "x", "eq": { "bogus": 1 }, "mod": { "type": "WOBBLE" } } } ] })";
  std::string err;
  CHECK_MSG(bank.addJson(text, false, &err), "%s", err.c_str());
  bank.apply(e, bank.find("T1"));
  CHECK(e.get("drive.on") == 1 && e.get("cab.on") == 1 && e.get("delay.on") == 1 && e.get("comp.on") == 1);
  CHECK(e.get("noise.on") == 0 && e.get("reverb.on") == 0);        // not listed: off
  CHECK_NEAR(e.get("drive.gain"), 0.9, 1e-6);
  CHECK(e.get("drive.mode") == 4);                                  // by name, any case
  CHECK_NEAR(e.get("delay.time"), 123, 1e-4);
  CHECK(e.get("delay.sync") == 2);
  CHECK_NEAR(e.get("out.trim"), -2.5, 1e-6);
  const float fdbk = e.get("delay.fdbk");
  bank.apply(e, bank.find("T1"), true);
  CHECK(e.get("drive.on") == 0 && e.get("reverb.on") == 1 && e.get("delay.on") == 1);
  CHECK_NEAR(e.get("delay.mix"), 0.6, 1e-6);
  CHECK_NEAR(e.get("delay.time"), 123, 1e-4);                       // scene B edits scene A, it does not start over
  CHECK(e.get("delay.fdbk") == fdbk);
  const Patch& bad = bank.at(bank.find("T2"));
  for (const char* part : { "No Such", "nope", "bogus", "WOBBLE" }) CHECK_MSG(bad.warnings.find(part) != std::string::npos, "no warning about %s", part);
  CHECK(!bank.addJson("{ \"patches\": 3 }", false, &err));
}

TEST(patches, user_patches_round_trip) {
  Engine e;
  PatchBank bank(e);
  bank.loadFactory();
  bank.apply(e, bank.find("Lead"));
  e.set("drive.gain", 0.33f); e.set("mod.on", 1); e.set("mod.type", 2); e.set("out.trim", 1.5f);
  const std::vector<float> a = bank.capture(e);
  e.set("delay.on", 0); e.set("reverb.decay", 6.5f);
  const std::vector<float> b = bank.capture(e);
  const int at = bank.putUser("My Lead", "note", a, b);
  CHECK(bank.at(at).user && bank.at(at).hasB && bank.at(at).bank == "User");

  Engine e2;
  PatchBank other(e2);
  std::string err;
  CHECK_MSG(other.addJson(bank.userJson(), true, &err), "%s", err.c_str());
  CHECK(other.size() == 1 && other.at(0).name == "My Lead" && other.at(0).warnings.empty());
  for (int scene = 0; scene < 2; scene++) {
    const std::vector<float>& want = scene ? b : a;
    const std::vector<float>& got = other.values(0, scene == 1);
    for (size_t k = 0; k < want.size(); k++) {
      const Engine::ParamRef& ref = e.param(bank.controlled()[k]);
      // values of a switched-off module are not saved; everything else must come back
      const bool on = want[size_t(std::find_if(bank.controlled().begin(), bank.controlled().end(), [&](int idx) { return e.param(idx).slot == ref.slot && e.param(idx).index < 0; }) - bank.controlled().begin())] > 0.5f;
      if (ref.id == "out.trim" || on || ref.index < 0) CHECK_MSG(std::abs(got[k] - want[k]) < 2e-3f, "%s scene %d: %g vs %g", ref.id.c_str(), scene, double(got[k]), double(want[k]));
    }
  }
  CHECK(bank.putUser("My Lead", "", a, {}) == at);                  // same name replaces
  CHECK(!bank.at(at).hasB);
  CHECK(bank.removeUser(at) && !bank.removeUser(0));                // factory patches cannot be removed
}

TEST(patches, every_patch_is_safe_and_at_one_loudness) {
  for (const Rendered& r : renders()) {
    CHECK_MSG(std::isfinite(r.f.lufs) && r.f.lufs > -60, "%s is silent or broken", r.key.c_str());
    CHECK_MSG(r.f.peak <= 20 * std::log10(double(Limiter::kCeiling)) + 0.01, "%s peaks at %.1f dB", r.key.c_str(), r.f.peak);
    // scene B is allowed to be the loud part of the song; scene A sits at the reference
    const bool b = r.key.size() > 3 && r.key.compare(r.key.size() - 3, 3, " #B") == 0;
    if (b) CHECK_MSG(r.f.lufs > kTargetLufs - 2.0 && r.f.lufs < kTargetLufs + 5.0, "%s is at %.1f LUFS", r.key.c_str(), r.f.lufs);
    else CHECK_MSG(std::abs(r.f.lufs - kTargetLufs) < 1.25, "%s is at %.1f LUFS, want %.1f", r.key.c_str(), r.f.lufs, kTargetLufs);
  }
}

// tests/golden/patches.txt holds one line per patch: loudness, crest, width and eight octave bands.
// A change in any module that alters how a patch sounds shows up here. Regenerate deliberately
// with `gx_tests patches.golden --update` and read the diff.
TEST(patches, golden_fingerprints) {
  const std::string path = state().source + "/tests/golden/patches.txt";
  auto line = [](const Rendered& r) {
    std::string s = r.key + " | " + fmt("%.2f %.2f %.3f", r.f.lufs, r.f.crest, r.f.width);
    for (double b : r.f.bands) s += fmt(" %.2f", b);
    return s;
  };
  if (state().update) {
    std::ofstream out(path, std::ios::binary);
    out << "# patch | LUFS crest width | octave bands 63 Hz .. 8 kHz (dB of total)\n";
    for (const Rendered& r : renders()) out << line(r) << "\n";
    std::printf("    wrote %s\n", path.c_str());
    return;
  }
  std::ifstream in(path);
  CHECK_MSG(in.good(), "missing %s (run gx_tests patches.golden --update)", path.c_str());
  std::map<std::string, std::vector<double>> want;
  std::string s;
  while (std::getline(in, s)) {
    if (s.empty() || s[0] == '#') continue;
    const size_t bar = s.find(" | ");
    if (bar == std::string::npos) continue;
    std::istringstream nums(s.substr(bar + 3));
    std::vector<double> v;
    for (double x; nums >> x;) v.push_back(x);
    want[s.substr(0, bar)] = v;
  }
  CHECK_MSG(want.size() == renders().size(), "golden file has %d entries, there are %d patches", int(want.size()), int(renders().size()));
  for (const Rendered& r : renders()) {
    const auto it = want.find(r.key);
    CHECK_MSG(it != want.end(), "%s is not in the golden file", r.key.c_str());
    if (it == want.end() || it->second.size() != 3 + r.f.bands.size()) continue;
    const std::vector<double>& w = it->second;
    // tolerances absorb compiler and platform differences in floating point, not changes in tone
    CHECK_MSG(std::abs(r.f.lufs - w[0]) < 0.5, "%s loudness %.2f, was %.2f", r.key.c_str(), r.f.lufs, w[0]);
    CHECK_MSG(std::abs(r.f.crest - w[1]) < 1.0, "%s crest %.2f, was %.2f", r.key.c_str(), r.f.crest, w[1]);
    CHECK_MSG(std::abs(r.f.width - w[2]) < 0.08, "%s width %.3f, was %.3f", r.key.c_str(), r.f.width, w[2]);
    for (size_t b = 0; b < r.f.bands.size(); b++) {
      const double tol = w[3 + b] < -45 ? 4.0 : w[3 + b] < -30 ? 2.0 : 0.75;       // nearly empty bands are noisy
      CHECK_MSG(std::abs(r.f.bands[b] - w[3 + b]) < tol, "%s band %d: %.2f, was %.2f", r.key.c_str(), int(b), r.f.bands[b], w[3 + b]);
    }
  }
}
