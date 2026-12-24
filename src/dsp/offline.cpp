#include "offline.h"
#include <algorithm>
#include <cstring>

namespace gx {

Audio render(Engine& e, const Audio& in, int block, double tailSeconds) {
  Audio out;
  out.sr = e.sampleRate();
  const int n = in.frames() + int(tailSeconds * out.sr);
  out.l.assign(size_t(n), 0.0f);
  out.r.assign(size_t(n), 0.0f);
  std::vector<float> a(size_t(block), 0.0f), b(size_t(block), 0.0f);
  for (int at = 0; at < n; at += block) {
    const int k = std::min(block, n - at);
    for (int i = 0; i < k; i++) {
      const int j = at + i;
      a[size_t(i)] = j < in.frames() ? in.l[size_t(j)] : 0.0f;
      b[size_t(i)] = j < in.frames() ? (in.stereo() ? in.r[size_t(j)] : in.l[size_t(j)]) : 0.0f;
    }
    const float* ins[2] = { a.data(), b.data() };
    float* outs[2] = { out.l.data() + at, out.r.data() + at };
    e.process(ins, 2, outs, 2, k);
  }
  return out;
}

std::unique_ptr<Module> makeModule(std::string_view id) {
  for (Factory f : moduleFactories()) {
    auto m = f();
    if (m->info().id == id) return m;
  }
  return nullptr;
}

std::vector<float> presetValues(const Module& m, std::string_view name) {
  const ModuleInfo& inf = m.info();
  if (name.empty()) return inf.defaults();
  const PresetDef* p = inf.preset(name);
  return p ? inf.presetValues(*p) : inf.defaults();
}

Audio runModule(Module& m, const std::vector<float>& params, const Audio& in, double tailSeconds, Shared* shared) {
  Shared local;
  Shared& s = shared ? *shared : local;
  if (!shared) {
    s.sr = in.sr;
    s.ctrl = in.sr <= 50000 ? 32 : in.sr <= 100000 ? 64 : 128;
    s.tickRate = in.sr / s.ctrl;
    s.looperSeconds = 4;
  }
  const ModuleInfo& inf = m.info();
  const std::vector<float> p = params.empty() ? inf.defaults() : params;
  m.prepare(s);
  m.reset();
  m.setActive(true);
  Audio out;
  out.sr = in.sr;
  const int n = in.frames() + int(tailSeconds * in.sr);
  out.l.assign(size_t(n), 0.0f);
  for (int i = 0; i < in.frames(); i++) out.l[size_t(i)] = in.l[size_t(i)];
  const bool two = inf.stereo || inf.kind == Kind::In;
  if (two) {
    out.r = out.l;
    if (in.stereo()) for (int i = 0; i < in.frames(); i++) out.r[size_t(i)] = in.r[size_t(i)];
  }
  for (int at = 0; at < n; at += s.ctrl) {
    const int k = std::min(s.ctrl, n - at);
    m.control(p.data(), s);
    m.process(out.l.data() + at, two ? out.r.data() + at : nullptr, k);
  }
  if (inf.kind == Kind::In) out.r.clear();
  return out;
}

}  // namespace gx
