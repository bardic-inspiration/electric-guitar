// The audio thread's end of the listening feature: a ring it writes to only while somebody listens.
// One reader, on any other thread.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>

namespace gx {

class ListenTap {
 public:
  ListenTap() : buf_(new std::atomic<float>[kSize]) { for (uint32_t i = 0; i < kSize; i++) buf_[i].store(0, std::memory_order_relaxed); }
  void listen(bool on) { on_.store(on, std::memory_order_release); }        // any thread
  bool listening() const { return on_.load(std::memory_order_relaxed); }
  // audio thread
  void push(const float* x, int n) noexcept {
    if (!on_.load(std::memory_order_relaxed)) return;
    const uint32_t w = w_.load(std::memory_order_relaxed);
    for (int i = 0; i < n; i++) buf_[(w + uint32_t(i)) % kSize].store(x[i], std::memory_order_relaxed);
    w_.store(w + uint32_t(n), std::memory_order_release);
  }
  // One reader: everything since the last call, at most `max`. After a stall the oldest is skipped.
  int pull(float* dst, int max) noexcept {
    const uint32_t w = w_.load(std::memory_order_acquire);
    uint32_t r = r_.load(std::memory_order_relaxed);
    if (w - r > kSize * 3 / 4) r = w - kSize / 2;
    const int n = int(std::min(w - r, uint32_t(max)));
    for (int i = 0; i < n; i++) dst[i] = buf_[(r + uint32_t(i)) % kSize].load(std::memory_order_relaxed);
    r_.store(r + uint32_t(n), std::memory_order_relaxed);
    return n;
  }
  void skip() noexcept { r_.store(w_.load(std::memory_order_acquire), std::memory_order_relaxed); }
  int waiting() const noexcept { return int(w_.load(std::memory_order_acquire) - r_.load(std::memory_order_relaxed)); }     // any thread

 private:
  static constexpr uint32_t kSize = 1u << 16;     // 1.4 s at 48 kHz, 0.34 s at 192 kHz
  std::unique_ptr<std::atomic<float>[]> buf_;
  std::atomic<uint32_t> w_{ 0 }, r_{ 0 };
  std::atomic<bool> on_{ false };
};

}  // namespace gx
