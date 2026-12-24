#include "log.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <ctime>
#include <filesystem>

namespace gx {
namespace fs = std::filesystem;

namespace {
// std::filesystem speaks char8_t in C++20; the rest of the code keeps UTF-8 in std::string
fs::path upath(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string ustr(const fs::path& p) { const std::u8string u = p.u8string(); return std::string(u.begin(), u.end()); }

int64_t ticks() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::string escape(const std::string& s) {
  std::string o;
  o.reserve(s.size() + 8);
  for (const char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': break;
      case '\t': o += ' '; break;
      default: if (static_cast<unsigned char>(c) >= 0x20) o += c;
    }
  }
  return o;
}
}  // namespace

const char* Log::levelName(LogLevel l) {
  switch (l) {
    case LogLevel::Error: return "error";
    case LogLevel::Warn: return "warn";
    case LogLevel::Info: return "info";
    case LogLevel::Debug: return "debug";
  }
  return "info";
}

Log& Log::get() {
  static Log instance;
  return instance;
}

Log::Log() : t0_(ticks()) {}
Log::~Log() { close(); }

double Log::now() const { return double(ticks() - t0_) * 1e-6; }

bool Log::open(const std::string& dir, int keep, size_t maxBytes) {
  close();
  std::lock_guard<std::mutex> lock(mu_);
  dir_ = dir; maxBytes_ = maxBytes; part_ = 0; bytes_ = 0;
  std::error_code ec;
  fs::create_directories(upath(dir), ec);

  // keep the newest sessions only
  std::vector<fs::path> old;
  for (fs::directory_iterator it(upath(dir), ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = ustr(it->path().filename());
    if (name.rfind("session-", 0) == 0 && it->path().extension() == ".jsonl") old.push_back(it->path());
  }
  std::sort(old.begin(), old.end());
  for (size_t i = 0; i + size_t(std::max(1, keep) - 1) < old.size(); i++) fs::remove(old[i], ec);

  const std::time_t tt = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &tt);
#else
  localtime_r(&tt, &tm);
#endif
  char stamp[40];
  std::strftime(stamp, sizeof stamp, "session-%Y%m%d-%H%M%S", &tm);
  stem_ = stamp;
  const fs::path p = upath(dir) / (stem_ + ".jsonl");
  path_ = ustr(p);
#if defined(_WIN32)
  file_ = _wfopen(p.wstring().c_str(), L"ab");
#else
  file_ = std::fopen(path_.c_str(), "ab");
#endif
  stop_ = false;
  thread_ = std::thread([this] { run(); });
  return file_ != nullptr;
}

void Log::close() {
  if (thread_.joinable()) {
    stop_ = true;
    thread_.join();
  }
  drain();
  std::lock_guard<std::mutex> lock(mu_);
  if (file_) { std::fclose(file_); file_ = nullptr; }
}

void Log::flush() {
  drain();
  std::lock_guard<std::mutex> lock(mu_);
  if (file_) std::fflush(file_);
}

void Log::rt(LogLevel l, const char* msg, float a, float b) noexcept {
  if (!enabled(l)) return;
  const uint32_t w = w_.load(std::memory_order_relaxed);
  if (w - r_.load(std::memory_order_acquire) >= kRing) { dropped_.fetch_add(1, std::memory_order_relaxed); return; }
  ring_[w % kRing] = { now(), msg, a, b, int(l) };
  w_.store(w + 1, std::memory_order_release);
}

void Log::write(LogLevel l, const char* src, const std::string& msg) {
  if (!enabled(l)) return;
  const double t = now();
  std::lock_guard<std::mutex> lock(mu_);
  emit(t, l, src, msg, false, 0, 0);
}

// mu_ held
void Log::emit(double t, LogLevel l, const char* src, const std::string& msg, bool nums, float a, float b) {
  char head[96];
  std::snprintf(head, sizeof head, "{\"t\":%.3f,\"lvl\":\"%s\",\"src\":\"%s\",\"msg\":\"", t, levelName(l), src);
  std::string line = head + escape(msg) + "\"";
  if (nums) {
    char tail[80];
    std::snprintf(tail, sizeof tail, ",\"a\":%.6g,\"b\":%.6g", std::isfinite(a) ? double(a) : 0.0, std::isfinite(b) ? double(b) : 0.0);
    line += tail;
  }
  line += "}";
  recent_.push_back(line);
  if (recent_.size() > 400) recent_.pop_front();
  pending_.push_back(std::move(line));
  if (pending_.size() > 4000) pending_.pop_front();   // no file to drain into: stay bounded
}

// mu_ held
void Log::rollover() {
  if (!file_) return;
  std::fclose(file_);
  part_++;
  bytes_ = 0;
  const fs::path p = upath(dir_) / (stem_ + "." + std::to_string(part_) + ".jsonl");
  path_ = ustr(p);
#if defined(_WIN32)
  file_ = _wfopen(p.wstring().c_str(), L"ab");
#else
  file_ = std::fopen(path_.c_str(), "ab");
#endif
}

void Log::drain() {
  std::lock_guard<std::mutex> lock(mu_);
  uint32_t r = r_.load(std::memory_order_relaxed);
  const uint32_t w = w_.load(std::memory_order_acquire);
  for (; r != w; r++) {
    const Rec& rec = ring_[r % kRing];
    emit(rec.t, LogLevel(rec.level), "audio", rec.msg ? rec.msg : "", true, rec.a, rec.b);
  }
  r_.store(r, std::memory_order_release);
  if (!file_) return;
  while (!pending_.empty()) {
    const std::string& line = pending_.front();
    std::fwrite(line.data(), 1, line.size(), file_);
    std::fputc('\n', file_);
    bytes_ += line.size() + 1;
    pending_.pop_front();
    if (bytes_ > maxBytes_) rollover();
    if (!file_) break;
  }
  if (file_) std::fflush(file_);
}

void Log::run() {
  while (!stop_.load()) {
    drain();
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
  }
}

std::vector<std::string> Log::tail(size_t maxLines) {
  drain();
  std::lock_guard<std::mutex> lock(mu_);
  const size_t n = std::min(maxLines, recent_.size());
  return std::vector<std::string>(recent_.end() - std::ptrdiff_t(n), recent_.end());
}

void logf(LogLevel l, const char* src, const char* fmt, ...) {
  Log& log = Log::get();
  if (!log.enabled(l)) return;
  char buf[1024];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  log.write(l, src, buf);
}

}  // namespace gx
