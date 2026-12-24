// 094 LOOPER - record what you just played and play over it. Sits after the effects, so a loop
// keeps the tone it was recorded with while you switch patches on top. With SYNC on BARS the
// recording starts on the bar line after the count-in and its length snaps to whole bars.
// commands: 1 main button (record -> play -> overdub -> play ...), 2 stop / play, 3 clear
// meters: 0 state, 1 position 0..1, 2 length (s), 3 layers
#include <algorithm>
#include <cmath>
#include <vector>
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kLevel, kSync };
enum State { Empty, Armed, Rec, Play, Dub, Stopped };

class Looper final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "looper"; m.name = "Looper"; m.tag = "LP"; m.kind = Kind::Util; m.order = 94; m.stereo = true;
      m.params = {
        pLin("level", "Level", -24, 6, 0, Unit::dB, 0.5f),
        pOpt("sync", "Sync", { "FREE", "BARS" }, 1),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    fs_ = s.sr;
    cap_ = std::max(1, int(std::min(s.looperSeconds, s.sr > 50000 ? 60.0 : 120.0) * s.sr));
    for (auto& b : buf_) b.assign(size_t(cap_), 0.0f);    // touched here so recording never faults a page
    fadeN_ = std::max(8, int(0.005 * s.sr));
    lvl_.setTime(0.02, s.tickRate);
    reset();
  }
  void reset() override {
    state_ = Empty; len_ = 0; pos_ = 0; closeAt_ = 0; layers_ = 0; play_ = 0; dub_ = 0; tr_ = nullptr;
    lvl_.reset();
    publish();
  }
  void command(int code, float) override {
    if (code == 1) pressMain_ = true;
    else if (code == 2) pressStop_ = true;
    else if (code == 3) pressClear_ = true;
  }

  void control(const float* p, Shared& s) override {
    tr_ = &s.transport;
    sync_ = p[kSync] > 0.5f;
    lvl_.tick(dbToLin(p[kLevel]), s.ctrl);
    if (pressClear_) { pressClear_ = false; state_ = Empty; len_ = 0; pos_ = 0; layers_ = 0; }
    if (pressStop_) {
      pressStop_ = false;
      if (state_ == Play || state_ == Dub) state_ = Stopped;
      else if (state_ == Stopped) { state_ = Play; pos_ = 0; }
      else if (state_ == Armed || state_ == Rec) { state_ = Empty; len_ = 0; }
    }
    if (pressMain_) {
      pressMain_ = false;
      switch (state_) {
        case Empty:
          if (sync_) {
            state_ = Armed;
            // remember the bar we are in; recording starts when the next one begins
            const double ph = tr_->phase - tr_->countBeats;
            armedBar_ = tr_->playing && ph >= 0 ? int(std::floor(ph / tr_->beats)) : -1;
            if (!tr_->playing) s.startRequest = true;
          } else {
            beginRecording();
          }
          break;
        case Armed: state_ = Empty; break;
        case Rec: requestClose(); break;
        case Play: state_ = Dub; layers_++; break;
        case Dub: state_ = Play; break;
        case Stopped: state_ = Play; pos_ = 0; break;
      }
    }
    publish();
  }

  void process(float* L, float* R, int n) override {
    for (int i = 0; i < n; i++) {
      const float xL = L[i], xR = R[i];
      const float lv = lvl_.step();
      if (state_ == Armed && tr_ && tr_->playing) {
        // start on the first bar line after the count-in
        const double ph = tr_->phase + tr_->inc * i - tr_->countBeats;
        if (ph >= -1e-9 && int(std::floor(ph / tr_->beats + 1e-9)) > armedBar_) beginRecording();
      }
      if (state_ == Rec) {
        buf_[0][size_t(len_)] = xL; buf_[1][size_t(len_)] = xR;
        len_++;
        if ((closeAt_ > 0 && len_ >= closeAt_) || len_ >= cap_) finishRecording();
        continue;                                   // nothing to play back yet
      }
      // playback fades in and out over a few milliseconds; overdub likewise
      const float pt = (state_ == Play || state_ == Dub) ? 1.0f : 0.0f, dt = state_ == Dub ? 1.0f : 0.0f;
      play_ += clamp(pt - play_, -1.0f / fadeN_, 1.0f / fadeN_);
      dub_ += clamp(dt - dub_, -1.0f / fadeN_, 1.0f / fadeN_);
      if (len_ > 0 && (play_ > 0 || dub_ > 0)) {
        const size_t k = size_t(pos_);
        const float pL = buf_[0][k], pR = buf_[1][k];
        if (dub_ > 0) { buf_[0][k] = pL + xL * dub_; buf_[1][k] = pR + xR * dub_; }
        L[i] = xL + pL * play_ * lv; R[i] = xR + pR * play_ * lv;
        if (++pos_ >= len_) pos_ = 0;
      }
    }
  }

 private:
  void beginRecording() { state_ = Rec; len_ = 0; pos_ = 0; closeAt_ = 0; layers_ = 1; play_ = 0; dub_ = 0; }
  // In sync mode the loop is rounded to whole bars: keep recording to the next bar line if the
  // button came early, trim back to the last one if it came late.
  void requestClose() {
    if (sync_ && tr_ && tr_->inc > 0) {
      const double barLen = double(tr_->beats) / tr_->inc;
      const int bars = std::max(1, int(std::lround(double(len_) / barLen)));
      closeAt_ = std::min(cap_, int(std::lround(bars * barLen)));
      if (len_ >= closeAt_) finishRecording();
    } else {
      closeAt_ = len_;
      finishRecording();
    }
  }
  void finishRecording() {
    const int total = len_;
    if (closeAt_ > 0 && closeAt_ < len_) len_ = closeAt_;
    if (len_ < fadeN_ * 4) { state_ = Empty; len_ = 0; return; }
    for (int i = 0; i < fadeN_; i++) {               // seal the seam
      const float g = float(i) / float(fadeN_);
      for (auto& b : buf_) { b[size_t(i)] *= g; b[size_t(len_ - 1 - i)] *= g; }
    }
    pos_ = (total - len_) % len_;                    // carry on in time if the loop was trimmed
    closeAt_ = 0; play_ = 1;
    state_ = Play;
  }
  void publish() {
    meter[0].store(float(state_), std::memory_order_relaxed);
    meter[1].store(len_ > 0 && state_ != Rec ? float(pos_) / float(len_) : 0.0f, std::memory_order_relaxed);
    meter[2].store(float(len_ / fs_), std::memory_order_relaxed);
    meter[3].store(float(layers_), std::memory_order_relaxed);
  }

  double fs_ = 48000;
  std::vector<float> buf_[2];
  int cap_ = 1, len_ = 0, pos_ = 0, closeAt_ = 0, layers_ = 0, fadeN_ = 240, armedBar_ = -1;
  State state_ = Empty;
  float play_ = 0, dub_ = 0;
  bool sync_ = true, pressMain_ = false, pressStop_ = false, pressClear_ = false;
  const Transport* tr_ = nullptr;
  Smooth lvl_;
};
}  // namespace

GX_MODULE(looper, Looper)
