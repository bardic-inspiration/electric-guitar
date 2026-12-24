// 00 IN - input trim and channel select. Receives the interface's two input channels and leaves
// the mono guitar signal in the left buffer.
// meters: 0 level after trim (peak), 1 channel 1 peak, 2 channel 2 peak
#include <algorithm>
#include <cmath>
#include "core/smooth.h"
#include "module.h"

namespace {
using namespace gx;
enum { kGain, kCh };

class In final : public Module {
 public:
  const ModuleInfo& info() const override {
    static const ModuleInfo i = [] {
      ModuleInfo m;
      m.id = "in"; m.name = "Input"; m.tag = "IN"; m.kind = Kind::In; m.order = 0;
      m.params = {
        pLin("gain", "Gain", -12, 24, 0, Unit::dB, 0.5f),
        pOpt("ch", "Chan", { "1", "2", "1+2" }, 0),
      };
      return m;
    }();
    return i;
  }
  void prepare(const Shared& s) override {
    for (auto* g : { &a_, &b_ }) g->setTime(0.012, s.tickRate);
    reset();
  }
  void reset() override { a_.reset(); b_.reset(); }
  void control(const float* p, Shared& s) override {
    const int ch = int(p[kCh] + 0.5f);
    const float g = dbToLin(p[kGain]);
    a_.tick((ch == 1 ? 0.0f : ch == 2 ? 0.5f : 1.0f) * g, s.ctrl);
    b_.tick((ch == 1 ? 1.0f : ch == 2 ? 0.5f : 0.0f) * g, s.ctrl);
  }
  void process(float* l, float* r, int n) override {
    float p1 = 0, p2 = 0, pk = 0;
    for (int i = 0; i < n; i++) {
      const float x1 = l[i], x2 = r ? r[i] : x1;
      p1 = std::max(p1, std::abs(x1)); p2 = std::max(p2, std::abs(x2));
      const float y = x1 * a_.step() + x2 * b_.step();
      pk = std::max(pk, std::abs(y));
      l[i] = y;
    }
    hold(meter[0], pk); hold(meter[1], p1); hold(meter[2], p2);
  }

 private:
  static void hold(std::atomic<float>& m, float v) {
    if (v > m.load(std::memory_order_relaxed)) m.store(v, std::memory_order_relaxed);
  }
  Smooth a_, b_;
};
}  // namespace

GX_MODULE(in, In)
