// Records a take to disk: the dry guitar as the effects receive it (mono, 32-bit float) and the
// finished sound (stereo, 24-bit), as two WAV files of the same length.
//
// The audio thread only copies samples into a lock-free ring; a background thread writes the files.
// Both signals travel in the same ring, so they stay aligned even if the disk falls behind and
// samples have to be dropped (which is counted). The WAV headers are refreshed while recording, so
// a take survives a crash.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace gx {

class Recorder {
 public:
  static constexpr double kMaxSeconds = 600;    // a forgotten recording ends by itself
  struct Result {
    double sampleRate = 0;
    uint64_t frames = 0;       // written to the files
    uint64_t dropped = 0;      // lost because the disk could not keep up
    float peak = 0;            // of the dry signal
    float inputPeak = 0;       // at the interface, before the input trim: 1 means it clipped
    std::string error;         // empty: both files are complete
    double seconds() const { return sampleRate > 0 ? double(frames) / sampleRate : 0; }
  };

  Recorder();
  ~Recorder();
  Recorder(const Recorder&) = delete;
  Recorder& operator=(const Recorder&) = delete;

  // Any thread but the audio thread. Paths are UTF-8.
  bool start(const std::string& dryPath, const std::string& wetPath, double sampleRate, std::string* error = nullptr);
  void stop();                                  // returns once the files are closed
  Result result() const;                        // of the last take, after stop()
  // False also once a take has ended by itself (time limit, disk error); call stop() then too.
  bool active() const noexcept { return on_.load(std::memory_order_acquire); }
  double seconds() const { return sr_ > 0 ? double(taken_.load(std::memory_order_relaxed)) / sr_ : 0; }

  // Audio thread. inputPeak: largest sample of this stretch at the interface.
  void push(const float* dry, const float* left, const float* right, int n, float inputPeak) noexcept;

 private:
  struct Files;
  void run();
  bool drain();

  static constexpr uint32_t kFrames = 1u << 17;   // 2.7 s at 48 kHz
  std::unique_ptr<float[]> ring_;                 // dry, left, right
  std::atomic<uint32_t> w_{ 0 }, r_{ 0 };
  std::atomic<bool> on_{ false };
  std::atomic<uint64_t> taken_{ 0 }, dropped_{ 0 };
  std::atomic<float> inputPeak_{ 0 };
  std::atomic<double> sr_{ 0 };
  uint64_t limit_ = 0;

  mutable std::mutex mu_;                         // start, stop, result; never taken on the audio thread
  std::unique_ptr<Files> files_;                  // the writer thread's while it runs
  std::thread thread_;
  Result result_;
};

}  // namespace gx
