// Parity with the web version: the JavaScript worklets in js/ are run under Node on the same input
// and compared with the C++ ports sample by sample. Covers every stage the web version implements
// itself (gate, compressor, envelope filter, modulation, limiter); the rest of its chain is built
// from the browser's own filter and delay nodes, which the C++ reproduces from the same formulas.
// Skipped, with a note, when Node is not installed.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include "core/limiter.h"
#include "util.h"

using namespace gx;
using namespace gxt;
namespace fs = std::filesystem;

namespace {
#if defined(_WIN32)
const char* const kNull = "NUL";
#else
const char* const kNull = "/dev/null";
#endif

bool haveNode() {
  static const bool ok = std::system((std::string("node --version > ") + kNull + " 2>&1").c_str()) == 0;
  return ok;
}

// stereo output of a web worklet for the mono input x
bool web(const char* file, const char* proc, const std::string& params, const std::vector<float>& x, Audio& out) {
  const fs::path dir = fs::temp_directory_path();
  const fs::path in = dir / "gx_parity_in.f32", res = dir / "gx_parity_out.f32";
  { std::ofstream f(in, std::ios::binary); f.write(reinterpret_cast<const char*>(x.data()), std::streamsize(x.size() * sizeof(float))); }
  std::string q = params;        // JSON on a command line: escape the quotes
  std::string esc;
  for (char c : q) { if (c == '"') esc += "\\\""; else esc += c; }
  const std::string cmd = "node \"" + state().source + "/tests/web/render.mjs\" \"" + state().source + "\" " + file + " " + proc + " 48000 \"" + esc + "\" \"" +
                          in.string() + "\" \"" + res.string() + "\"";
  if (std::system(cmd.c_str()) != 0) return false;
  std::ifstream f(res, std::ios::binary);
  std::vector<float> raw(x.size() * 2);
  f.read(reinterpret_cast<char*>(raw.data()), std::streamsize(raw.size() * sizeof(float)));
  out.sr = 48000;
  out.l.resize(x.size()); out.r.resize(x.size());
  for (size_t i = 0; i < x.size(); i++) { out.l[i] = raw[2 * i]; out.r[i] = raw[2 * i + 1]; }
  std::error_code ec;
  fs::remove(in, ec); fs::remove(res, ec);
  return true;
}

// error relative to the signal, dB
double errorDb(const std::vector<float>& a, const std::vector<float>& b) {
  double e = 0, s = 1e-20;
  const size_t n = std::min(a.size(), b.size());
  for (size_t i = 0; i < n; i++) { e += double(a[i] - b[i]) * (a[i] - b[i]); s += double(b[i]) * b[i]; }
  return 10 * std::log10(e / s + 1e-30);
}

std::vector<float> input() {
  Audio a = phrase("mixed", 48000, 2.0);
  a.l.resize(a.l.size() / 128 * 128);         // the web side works in whole 128-sample blocks
  return a.l;
}

void compare(const char* id, const char* file, const char* proc, const std::vector<float>& p, const std::string& json, bool stereo, double limitDb) {
  const std::vector<float> x = input();
  Audio js;
  CHECK_MSG(web(file, proc, json, x, js), "could not run the web %s", id);
  if (js.l.empty()) return;
  auto m = makeModule(id);
  const Audio cpp = runModule(*m, p, mono(x));
  const double eL = errorDb(cpp.l, js.l), eR = stereo ? errorDb(cpp.r, js.r) : -200;
  CHECK_MSG(eL < limitDb && eR < limitDb, "%s %s: differs from the web version by %.1f / %.1f dB", id, json.c_str(), eL, eR);
}
}  // namespace

TEST(parity, gate) {
  if (!haveNode()) { std::printf("    (node not found: skipped)\n"); return; }
  auto m = makeModule("noise");
  compare("noise", "js/modules/noise.js", "gx-gate", with(*m, { { "thresh", -38 }, { "release", 80 }, { "depth", 50 } }), R"({"thresh":-38,"release":80,"depth":50})", false, -90);
  compare("noise", "js/modules/noise.js", "gx-gate", with(*m, { { "thresh", -62 }, { "release", 120 }, { "depth", 60 } }), R"({"thresh":-62,"release":120,"depth":60})", false, -90);
}

TEST(parity, compressor) {
  if (!haveNode()) { std::printf("    (node not found: skipped)\n"); return; }
  auto m = makeModule("comp");
  compare("comp", "js/modules/comp.js", "gx-comp", with(*m, { { "thresh", -30 }, { "ratio", 6 }, { "attack", 3 }, { "release", 120 }, { "level", 8 }, { "mix", 1 } }),
          R"({"thresh":-30,"ratio":6,"attack":3,"release":120,"level":8,"mix":1})", false, -80);
  compare("comp", "js/modules/comp.js", "gx-comp", with(*m, { { "thresh", -18 }, { "ratio", 2 }, { "attack", 25 }, { "release", 300 }, { "level", 3 }, { "mix", 0.6f } }),
          R"({"thresh":-18,"ratio":2,"attack":25,"release":300,"level":3,"mix":0.6})", false, -80);
}

TEST(parity, envelope_filter) {
  if (!haveNode()) { std::printf("    (node not found: skipped)\n"); return; }
  auto m = makeModule("filter");
  for (int mode = 0; mode < 4; mode++) {
    const std::string json = "{\"mode\":" + std::to_string(mode) + R"(,"freq":420,"q":5,"env":0.7,"rate":2.2,"depth":0.3})";
    compare("filter", "js/modules/filter.js", "gx-filter",
            with(*m, { { "mode", float(mode) }, { "freq", 420 }, { "reso", 5 }, { "env", 0.7f }, { "rate", 2.2f }, { "depth", 0.3f } }), json, false, -50);
  }
}

TEST(parity, modulation) {
  if (!haveNode()) { std::printf("    (node not found: skipped)\n"); return; }
  auto m = makeModule("mod");
  for (int type = 0; type < 5; type++) {
    const std::string json = "{\"type\":" + std::to_string(type) + R"(,"rate":1.3,"depth":0.6,"fdbk":0.4,"mix":0.5})";
    compare("mod", "js/modules/mod.js", "gx-mod", with(*m, { { "type", float(type) }, { "rate", 1.3f }, { "depth", 0.6f }, { "fdbk", 0.4f }, { "mix", 0.5f } }), json, true, -50);
  }
}

TEST(parity, limiter) {
  if (!haveNode()) { std::printf("    (node not found: skipped)\n"); return; }
  std::vector<float> x = input();
  for (float& v : x) v *= 8;                   // well over the ceiling
  Audio js;
  CHECK(web("js/core/engine.js", "gx-limit", "{}", x, js));
  if (js.l.empty()) return;
  Limiter lim;
  lim.prepare(48000);
  std::vector<float> l = x, r = x;
  lim.process(l.data(), r.data(), int(l.size()));
  CHECK_MSG(errorDb(l, js.l) < -90, "limiter differs by %.1f dB", errorDb(l, js.l));
}
