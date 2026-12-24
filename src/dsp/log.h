// Logging that is safe to call from the audio thread.
//
// The audio thread never formats text or touches a file: rt() drops a fixed-size record (a string
// literal and two numbers) into a lock-free ring. Every other thread uses write(). A background
// thread drains both and appends JSON lines to the session's log file:
//   {"t":12.345,"lvl":"warn","src":"audio","msg":"overrun","a":3.1,"b":128}
// Each run starts a new file; the oldest are deleted so the folder holds at most `keep` sessions,
// and a session that grows past `maxBytes` rolls over to a continuation file.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace gx {

enum class LogLevel : int { Error = 0, Warn = 1, Info = 2, Debug = 3 };

class Log {
 public:
  static Log& get();
  ~Log();

  // Starts the writer. Returns false if the folder cannot be written; logging then stays in memory.
  bool open(const std::string& dir, int keep = 8, size_t maxBytes = 4u << 20);
  void close();
  void flush();
  void setLevel(LogLevel l) { level_.store(int(l)); }
  LogLevel level() const { return LogLevel(level_.load()); }
  bool enabled(LogLevel l) const { return int(l) <= level_.load(std::memory_order_relaxed); }
  const std::string& path() const { return path_; }

  // Audio thread. `msg` must be a string literal (it is read later, on another thread).
  void rt(LogLevel l, const char* msg, float a = 0, float b = 0) noexcept;
  // Any other thread.
  void write(LogLevel l, const char* src, const std::string& msg);

  // The last lines written, newest last: for the diagnostics view and the exported report.
  std::vector<std::string> tail(size_t maxLines = 200);
  uint32_t dropped() const { return dropped_.load(); }

  static const char* levelName(LogLevel l);

 private:
  Log();
  void run();
  void drain();
  void emit(double t, LogLevel l, const char* src, const std::string& msg, bool nums, float a, float b);
  void rollover();
  double now() const;

  struct Rec { double t; const char* msg; float a, b; int level; };
  static constexpr uint32_t kRing = 1024;
  Rec ring_[kRing] = {};
  std::atomic<uint32_t> w_{ 0 }, r_{ 0 }, dropped_{ 0 };
  std::atomic<int> level_{ int(LogLevel::Info) };

  std::mutex mu_;                 // guards everything below; never taken on the audio thread
  std::deque<std::string> pending_, recent_;
  std::string dir_, path_, stem_;
  std::FILE* file_ = nullptr;
  size_t bytes_ = 0, maxBytes_ = 4u << 20;
  int part_ = 0;
  std::thread thread_;
  std::atomic<bool> stop_{ false };
  int64_t t0_ = 0;
};

// Convenience for non-audio threads.
void logf(LogLevel l, const char* src, const char* fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

}  // namespace gx
