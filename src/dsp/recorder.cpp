#include "recorder.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace gx {
namespace {

std::filesystem::path upath(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

// A WAV file that grows. Little-endian, like every machine this runs on.
class WavStream {
 public:
  WavStream(const std::string& path, int channels, int bits, double sr)
      : f_(upath(path), std::ios::binary | std::ios::trunc), ch_(channels), bits_(bits), sr_(uint32_t(sr + 0.5)) { header(); }
  bool ok() const { return bool(f_); }
  void write(const std::vector<unsigned char>& bytes) { f_.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); data_ += uint32_t(bytes.size()); }
  // makes what has been written so far a valid file
  void commit() {
    f_.seekp(0);
    header();
    f_.seekp(0, std::ios::end);
    f_.flush();
  }

 private:
  void header() {
    unsigned char h[44];
    const auto u32 = [&h](int at, uint32_t v) { for (int i = 0; i < 4; i++) h[at + i] = static_cast<unsigned char>(v >> (8 * i)); };
    const auto u16 = [&h](int at, uint32_t v) { for (int i = 0; i < 2; i++) h[at + i] = static_cast<unsigned char>(v >> (8 * i)); };
    const uint32_t frame = uint32_t(ch_ * bits_ / 8);
    std::memcpy(h, "RIFF", 4); u32(4, 36 + data_); std::memcpy(h + 8, "WAVEfmt ", 8);
    u32(16, 16); u16(20, bits_ == 32 ? 3 : 1); u16(22, uint32_t(ch_)); u32(24, sr_); u32(28, sr_ * frame); u16(32, frame); u16(34, uint32_t(bits_));
    std::memcpy(h + 36, "data", 4); u32(40, data_);
    f_.write(reinterpret_cast<const char*>(h), 44);
  }
  std::ofstream f_;
  int ch_, bits_;
  uint32_t sr_, data_ = 0;
};

void put24(std::vector<unsigned char>& out, float x) {
  const int32_t v = int32_t(std::lround(double(std::clamp(x, -1.0f, 1.0f)) * 8388607.0));
  for (int i = 0; i < 3; i++) out.push_back(static_cast<unsigned char>(uint32_t(v) >> (8 * i)));
}

}  // namespace

struct Recorder::Files {
  WavStream dry, wet;
  std::vector<unsigned char> d, w;
  uint64_t frames = 0, committed = 0;
  float peak = 0;
  std::string error;
};

Recorder::Recorder() = default;
Recorder::~Recorder() { stop(); }

bool Recorder::start(const std::string& dryPath, const std::string& wetPath, double sampleRate, std::string* error) {
  stop();
  std::lock_guard<std::mutex> lock(mu_);
  result_ = {};
  auto files = std::unique_ptr<Files>(new Files{ WavStream(dryPath, 1, 32, sampleRate), WavStream(wetPath, 2, 24, sampleRate), {}, {}, 0, 0, 0, {} });
  if (!files->dry.ok() || !files->wet.ok()) {
    if (error) *error = "cannot write " + (files->dry.ok() ? wetPath : dryPath);
    return false;
  }
  files_ = std::move(files);
  if (!ring_) ring_.reset(new float[size_t(kFrames) * 3]());
  r_.store(w_.load());
  taken_ = 0; dropped_ = 0; inputPeak_ = 0;
  sr_ = sampleRate;
  limit_ = uint64_t(kMaxSeconds * sampleRate);
  on_.store(true, std::memory_order_release);
  thread_ = std::thread([this] { run(); });
  return true;
}

void Recorder::stop() {
  std::lock_guard<std::mutex> lock(mu_);
  on_.store(false, std::memory_order_release);
  if (!thread_.joinable()) return;
  thread_.join();
  result_.sampleRate = sr_;
  result_.frames = files_->frames;
  result_.dropped = dropped_;
  result_.peak = files_->peak;
  result_.inputPeak = inputPeak_;
  result_.error = files_->error;
  files_.reset();
}

Recorder::Result Recorder::result() const {
  std::lock_guard<std::mutex> lock(mu_);
  return result_;
}

void Recorder::push(const float* dry, const float* left, const float* right, int n, float inputPeak) noexcept {
  if (!on_.load(std::memory_order_acquire)) return;
  const uint64_t taken = taken_.load(std::memory_order_relaxed);
  if (taken >= limit_) { on_.store(false, std::memory_order_release); return; }
  if (inputPeak > inputPeak_.load(std::memory_order_relaxed)) inputPeak_.store(inputPeak, std::memory_order_relaxed);
  const uint32_t w = w_.load(std::memory_order_relaxed);
  if (kFrames - (w - r_.load(std::memory_order_acquire)) < uint32_t(n)) { dropped_.fetch_add(uint64_t(n), std::memory_order_relaxed); return; }
  for (int i = 0; i < n; i++) {
    float* f = ring_.get() + size_t((w + uint32_t(i)) % kFrames) * 3;
    f[0] = dry[i]; f[1] = left[i]; f[2] = right[i];
  }
  w_.store(w + uint32_t(n), std::memory_order_release);
  taken_.store(taken + uint64_t(n), std::memory_order_relaxed);
}

// Writer thread: moves what has arrived to the files. False when the disk refuses.
bool Recorder::drain() {
  Files& f = *files_;
  const uint32_t r = r_.load(std::memory_order_relaxed), w = w_.load(std::memory_order_acquire);
  const uint32_t n = w - r;
  if (n == 0) return true;
  f.d.resize(size_t(n) * 4);
  f.w.clear();
  f.w.reserve(size_t(n) * 6);
  for (uint32_t i = 0; i < n; i++) {
    const float* x = ring_.get() + size_t((r + i) % kFrames) * 3;
    std::memcpy(f.d.data() + size_t(i) * 4, x, 4);
    f.peak = std::max(f.peak, std::abs(x[0]));
    put24(f.w, x[1]); put24(f.w, x[2]);
  }
  r_.store(w, std::memory_order_release);
  f.dry.write(f.d); f.wet.write(f.w);
  f.frames += n;
  if (double(f.frames - f.committed) > 2 * sr_) { f.dry.commit(); f.wet.commit(); f.committed = f.frames; }
  return f.dry.ok() && f.wet.ok();
}

void Recorder::run() {
  Files& f = *files_;
  for (;;) {
    const bool last = !on_.load(std::memory_order_acquire);
    if (!drain()) break;
    if (last) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  f.dry.commit(); f.wet.commit();
  if (!f.dry.ok() || !f.wet.ok()) f.error = "the disk stopped taking the recording (is it full?)";
  on_.store(false, std::memory_order_release);
}

}  // namespace gx
