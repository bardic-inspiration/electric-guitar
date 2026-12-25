// Takes: what ends up in the two files, and that recording never disturbs the sound.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>
#include "patches.h"
#include "util.h"

using namespace gx;
using namespace gxt;

namespace {
namespace fs = std::filesystem;
struct TempDir {
  fs::path dir;
  TempDir() {
    dir = fs::temp_directory_path() / ("gx-takes-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
  }
  ~TempDir() { std::error_code ec; fs::remove_all(dir, ec); }
  std::string operator/(const char* name) const { return (dir / name).string(); }
};
void rig(Engine& e, const char* patch, double sr = 48000) {
  e.setLooperSeconds(1);
  PatchBank bank(e);
  bank.loadFactory();
  const int i = bank.find(patch);
  CHECK(i >= 0);
  if (i >= 0) bank.apply(e, i, false);
  e.prepare(sr);
}
double worst(const std::vector<float>& a, const std::vector<float>& b) {
  double w = a.size() == b.size() ? 0 : 1e9;
  for (size_t i = 0; i < a.size() && i < b.size(); i++) w = std::max(w, double(std::abs(a[i] - b[i])));
  return w;
}
}  // namespace

TEST(recorder, dry_take_through_the_same_patch_gives_the_wet_take) {
  TempDir t;
  const Audio in = phrase("mixed", 48000, 2);
  Engine e;
  rig(e, "Reptilia");
  e.set("in.gain", 6);
  e.reset();
  CHECK(e.recorder().start(t / "dry.wav", t / "wet.wav", 48000));
  const Audio heard = render(e, in, 128);
  e.recorder().stop();
  const Recorder::Result res = e.recorder().result();
  CHECK(res.error.empty() && res.dropped == 0);
  CHECK_MSG(res.frames == uint64_t(in.frames()), "%d frames", int(res.frames));

  Audio dry, wet;
  CHECK(readWav(t / "dry.wav", dry) && readWav(t / "wet.wav", wet));
  CHECK(!dry.stereo() && wet.stereo() && dry.sr == 48000 && wet.sr == 48000);
  // the trim is in the dry take (after its 12 ms glide), so the effects see the same level again
  const float g = std::pow(10.0f, 6.0f / 20.0f);
  double off = 0;
  for (int i = 9600; i < in.frames(); i++) off = std::max(off, double(std::abs(dry.l[size_t(i)] - g * in.l[size_t(i)])));
  CHECK_MSG(off < 1e-4, "dry take is off by %g", off);
  CHECK_NEAR(res.inputPeak, std::pow(10.0, peakDb(in.l.data(), in.frames()) / 20), 1e-4);

  Engine again;
  rig(again, "Reptilia");
  const Audio y = render(again, dry, 64);
  // the first moments differ by the power-on fade, which comes after the tap
  Audio a = y, b = wet;
  a.l.erase(a.l.begin(), a.l.begin() + 2400); b.l.erase(b.l.begin(), b.l.begin() + 2400);
  CHECK_MSG(worst(a.l, b.l) < 1e-5, "replayed take differs from the recorded sound by %g", worst(a.l, b.l));
  a = heard; b = wet;
  a.r.erase(a.r.begin(), a.r.begin() + 2400); b.r.erase(b.r.begin(), b.r.begin() + 2400);
  CHECK_MSG(worst(a.r, b.r) < 1e-6, "wet take differs from the output by %g", worst(a.r, b.r));
}

TEST(recorder, does_not_change_the_sound_and_ignores_mute) {
  TempDir t;
  const Audio in = phrase("riff", 48000, 1);
  Engine a, b;
  rig(a, "Glass"); rig(b, "Glass");
  CHECK(a.recorder().start(t / "d.wav", t / "w.wav", 48000));
  const Audio x = render(a, in, 64), y = render(b, in, 64);
  CHECK(worst(x.l, y.l) == 0 && worst(x.r, y.r) == 0);
  a.setMute(true);
  render(a, in, 64);
  a.recorder().stop();
  Audio wet;
  CHECK(readWav(t / "w.wav", wet));
  CHECK(wet.frames() == 2 * in.frames());
  if (wet.frames() == 2 * in.frames()) CHECK(peakDb(wet.l.data() + in.frames(), in.frames()) > -40);
}

TEST(recorder, follows_the_selected_channel_and_sees_clipping_there) {
  TempDir t;
  Audio in;
  in.l = sine(220, 0.5, 48000, 1.0f);           // channel 1 clips, channel 2 is healthy
  in.r = sine(330, 0.5, 48000, 0.2f);
  for (const int ch : { 0, 1 }) {
    Engine e;
    rig(e, "Dry");
    e.set("in.ch", float(ch));
    e.reset();
    CHECK(e.recorder().start(t / "d.wav", t / "w.wav", 48000));
    render(e, in, 64);
    e.recorder().stop();
    CHECK_NEAR(e.recorder().result().inputPeak, ch == 0 ? 1.0 : 0.2, 1e-3);
    CHECK_NEAR(e.recorder().result().peak, ch == 0 ? 1.0 : 0.2, 2e-2);
  }
}

TEST(recorder, a_new_sample_rate_ends_the_take_with_whole_files) {
  TempDir t;
  Engine e;
  rig(e, "Dry");
  CHECK(e.recorder().start(t / "d.wav", t / "w.wav", 48000));
  render(e, phrase("lead", 48000, 0.5), 64);
  e.prepare(44100);
  CHECK(!e.recorder().active());
  Audio dry;
  CHECK(readWav(t / "d.wav", dry));
  CHECK(dry.sr == 48000 && dry.frames() == 24000);
}

TEST(recorder, a_take_is_readable_while_it_runs_and_ends_at_the_limit) {
  TempDir t;
  Recorder r;
  const double sr = 1000;                       // a low rate reaches the limit quickly
  CHECK(r.start(t / "d.wav", t / "w.wav", sr));
  std::vector<float> x(100, 0.25f);
  int pushed = 0;
  for (; pushed < 7000; pushed += 100) r.push(x.data(), x.data(), x.data(), 100, 0.25f);
  Audio part;
  for (int i = 0; i < 100 && part.frames() == 0; i++) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); part = {}; readWav(t / "d.wav", part); }
  CHECK_MSG(part.frames() >= 2000, "%d frames readable during the take", part.frames());
  while (r.active() && pushed < 700000) {
    r.push(x.data(), x.data(), x.data(), 100, 0.25f);
    pushed += 100;
    if (pushed % 50000 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(60));
  }
  CHECK(!r.active());
  r.stop();
  CHECK(r.result().dropped == 0);
  CHECK_NEAR(r.result().seconds(), Recorder::kMaxSeconds, 0.2);
}

TEST(recorder, reports_a_folder_it_cannot_write) {
  TempDir t;
  Recorder r;
  std::string err;
  CHECK(!r.start(t / "missing/d.wav", t / "missing/w.wav", 48000, &err));
  CHECK(!err.empty() && !r.active());
}
