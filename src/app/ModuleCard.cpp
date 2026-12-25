#include "ModuleCard.h"
#include <cmath>

namespace gxapp {

namespace {
constexpr int kPad = 12, kTopPad = 7, kHead = 24, kPic = 30, kSag = 56;
constexpr float kTau = juce::MathConstants<float>::twoPi;
}

// The strip between the header and the knobs. What it shows depends on the module: a response
// curve, a transfer curve, a meter, the echoes about to happen.
class ModuleCard::Picture : public juce::Component {
 public:
  Picture(ModuleCard& c) : card_(c), id_(c.info_.id) { setInterceptsMouseClicks(false, false); }

  void refresh(bool valuesChanged) {
    auto& mod = card_.proc_.engine.module(card_.slot_);
    bool dirty = valuesChanged;
    const auto take = [&](int k) { return mod.meter[size_t(k)].exchange(0, std::memory_order_relaxed); };
    const auto peek = [&](int k) { return mod.meter[size_t(k)].load(std::memory_order_relaxed); };
    const auto ease = [&](float& v, float target, float fall) {
      const float was = v;
      v = target > v ? target : v + (target - v) * fall;
      if (std::abs(v - was) > 1e-4f) dirty = true;
    };
    if (id_ == "in") ease(a_, take(0), 0.25f);
    else if (id_ == "noise") { ease(a_, take(0), 0.3f); const float g = peek(1); if (std::abs(g - b_) > 1e-3f) { b_ = g; dirty = true; } }
    else if (id_ == "comp") { ease(a_, take(0), 0.3f); ease(b_, take(1), 0.3f); }
    else if (id_ == "filter" || id_ == "amp" || id_ == "delay") { const float v = peek(0); if (std::abs(v - a_) > 1e-4f * (1 + std::abs(v))) { a_ = v; dirty = true; } }
    else if (id_ == "looper" || id_ == "tempo") {
      for (int k = 0; k < 4; k++) { const float v = peek(k); if (v != m_[k]) { m_[k] = v; dirty = true; } }
    } else if (id_ == "out") {
      ease(a_, card_.proc_.engine.takeOutPeak(0), 0.25f);
      ease(b_, card_.proc_.engine.takeOutPeak(1), 0.25f);
      const float lim = card_.proc_.engine.takeLimiterGain();
      const float was = c_;
      c_ = lim < c_ ? lim : c_ + (1 - c_) * 0.2f;
      if (std::abs(c_ - was) > 1e-4f) dirty = true;
    } else if (id_ == "mod") { phase_ += card_.vals_.size() > 1 ? card_.vals_[1] / 30.0f : 0; phase_ -= std::floor(phase_); if (card_.on_) dirty = true; }
    if (dirty && id_ == "amp" && !valuesChanged) repaint(getLocalBounds().removeFromRight(kSag));    // the curve costs more than the bar
    else if (dirty) repaint();
  }

  void paint(juce::Graphics& g) override {
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    const auto& v = card_.vals_;
    // ink draws what is set, lamplight what the guitar is doing to it; a bypassed module has no light
    const float dim = card_.on_ ? 1.0f : 0.75f;
    const juce::Colour ink = p.ink.withMultipliedAlpha(dim), soft = p.ink2.withMultipliedAlpha(dim), track = p.track, live = card_.on_ ? p.lamp : soft;
    auto& mod = card_.proc_.engine.module(card_.slot_);
    const auto bar = [&](juce::Rectangle<float> b, float frac, juce::Colour c) {
      g.setColour(p.slot); g.fillRoundedRectangle(b, 1.5f);
      g.setColour(c); g.fillRoundedRectangle(b.withWidth(b.getWidth() * juce::jlimit(0.0f, 1.0f, frac)), 1.5f);
    };
    const auto dbFrac = [](float lin, float floor) { return (dbOf(lin) - floor) / -floor; };
    const auto caption = [&](const juce::String& t, juce::Rectangle<float> a, juce::Justification j = juce::Justification::centredLeft) { drawLabel(g, t, a, j, soft, 8.5f, 0.1f); };
    const auto reading = [&](const juce::String& t) { drawText(g, t, r.withHeight(11), juce::Justification::centredRight, soft, mono(10)); };

    if (id_ == "eq" || id_ == "cab" || id_ == "amp") {
      if (id_ == "amp") {
        // power-supply sag, as it happens
        auto s = r.removeFromRight(float(kSag)).withTrimmedLeft(10);
        caption("SAG", s.removeFromTop(11));
        bar(s.removeFromTop(9).withSizeKeepingCentre(s.getWidth(), 5), a_ * 3.0f, live);
        if (!touches(g, r)) return;
      }
      constexpr int N = 72;
      float hz[N], db[N];
      for (int i = 0; i < N; i++) hz[i] = 40.0f * std::pow(400.0f, float(i) / float(N - 1));
      if (!mod.response(v.data(), hz, db, N, card_.proc_.engine.sampleRate() > 0 ? card_.proc_.engine.sampleRate() : 48000.0)) return;
      float top = 12, range = 24;
      if (id_ != "eq") { float mx = -200; for (float d : db) mx = juce::jmax(mx, d); for (float& d : db) d -= mx; top = 3; range = 30; }
      juce::Path path;
      for (int i = 0; i < N; i++) {
        const float x = r.getX() + r.getWidth() * float(i) / float(N - 1);
        const float y = r.getY() + 2 + (r.getHeight() - 5) * juce::jlimit(0.0f, 1.0f, (top - db[i]) / range);
        if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
      }
      g.setColour(track);
      for (float f : { 100.0f, 1000.0f, 10000.0f }) {
        const float x = r.getX() + r.getWidth() * std::log(f / 40.0f) / std::log(400.0f);
        g.fillRect(x, r.getY() + 2, 1.0f, r.getHeight() - 5);
      }
      if (id_ == "eq") g.fillRect(r.getX(), r.getY() + 2 + (r.getHeight() - 5) * 0.5f, r.getWidth(), 1.0f);
      juce::Path fill = path;
      fill.lineTo(r.getRight(), r.getBottom() - 1); fill.lineTo(r.getX(), r.getBottom() - 1); fill.closeSubPath();
      g.setColour(ink.withMultipliedAlpha(0.08f));
      g.fillPath(fill);
      g.setColour(ink);
      g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));
    } else if (id_ == "drive") {
      constexpr int N = 64;
      float x[N], y[N];
      for (int i = 0; i < N; i++) x[i] = -1.0f + 2.0f * float(i) / float(N - 1);
      if (!mod.transfer(v.data(), x, y, N)) return;
      auto sq = r.withSizeKeepingCentre(juce::jmin(r.getWidth(), 110.0f), r.getHeight() - 4);
      g.setColour(track);
      g.fillRect(sq.getX(), sq.getCentreY(), sq.getWidth(), 1.0f);
      g.fillRect(sq.getCentreX(), sq.getY(), 1.0f, sq.getHeight());
      juce::Path path;
      for (int i = 0; i < N; i++) {
        const float px = sq.getX() + sq.getWidth() * float(i) / float(N - 1), py = sq.getCentreY() - juce::jlimit(-1.0f, 1.0f, y[i]) * sq.getHeight() * 0.46f;
        if (i == 0) path.startNewSubPath(px, py); else path.lineTo(px, py);
      }
      g.setColour(ink);
      g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));
    } else if (id_ == "in") {
      auto b = r.withSizeKeepingCentre(r.getWidth(), 5).translated(0, 2);
      caption("LEVEL", r.withHeight(11));
      reading(a_ > 0.891f ? juce::String("hot") : a_ < 1e-4f ? juce::String("quiet") : number(dbOf(a_), 0) + " dB");
      bar(b, dbFrac(a_, -60), a_ > 0.891f ? p.alert : live);
    } else if (id_ == "noise") {
      caption(b_ > 0.5f ? "OPEN" : "CLOSED", r.withHeight(11));
      auto b = r.withSizeKeepingCentre(r.getWidth(), 5).translated(0, 2);
      bar(b, dbFrac(a_, -90), b_ > 0.5f ? live : soft);
      const float th = v.empty() ? -60.0f : v[0];
      const auto mark = juce::Rectangle<float>(b.getX() + b.getWidth() * juce::jlimit(0.0f, 1.0f, (th + 90) / 90), b.getY() - 3, 1.5f, b.getHeight() + 6);
      g.setColour(ink); g.fillRect(mark);
      g.setColour(p.capInk); g.fillRect(mark.getIntersection(b));
    } else if (id_ == "comp") {
      caption("REDUCTION", r.withHeight(11));
      reading(number(-a_, 1) + " dB");
      auto b = r.withSizeKeepingCentre(r.getWidth(), 5).translated(0, 2);
      g.setColour(p.slot); g.fillRoundedRectangle(b, 1.5f);
      const float f = juce::jlimit(0.0f, 1.0f, a_ / 24.0f);
      g.setColour(live); g.fillRoundedRectangle(b.withLeft(b.getRight() - b.getWidth() * f), 1.5f);
    } else if (id_ == "filter") {
      // the band where the filter is sitting right now
      const float fc = a_ > 10 ? a_ : (v.size() > 1 ? v[1] : 500.0f);
      const float x = r.getX() + r.getWidth() * juce::jlimit(0.0f, 1.0f, std::log(fc / 40.0f) / std::log(400.0f));
      const float q = v.size() > 2 ? v[2] : 3.0f, w = juce::jlimit(8.0f, 60.0f, 70.0f / q);
      const int mode = v.empty() ? 0 : int(v[0] + 0.5f);
      juce::Path path;
      const float base = r.getBottom() - 3, peak = r.getY() + 3, mid = r.getY() + r.getHeight() * 0.55f;
      if (mode == 0) { path.startNewSubPath(r.getX(), mid); path.lineTo(x - w * 0.6f, mid); path.quadraticTo(x - w * 0.15f, mid, x, peak); path.quadraticTo(x + w * 0.2f, base, x + w, base); path.lineTo(r.getRight(), base); }
      else if (mode == 2) { path.startNewSubPath(r.getX(), base); path.lineTo(x - w, base); path.quadraticTo(x - w * 0.2f, base, x, peak); path.quadraticTo(x + w * 0.15f, mid, x + w * 0.6f, mid); path.lineTo(r.getRight(), mid); }
      else { path.startNewSubPath(r.getX(), base); path.lineTo(x - w, base); path.quadraticTo(x - w * 0.25f, base, x, peak); path.quadraticTo(x + w * 0.25f, base, x + w, base); path.lineTo(r.getRight(), base); }
      g.saveState();
      g.reduceClipRegion(getLocalBounds());
      g.setColour(card_.on_ ? p.accent : soft);
      g.strokePath(path, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved));
      g.restoreState();
    } else if (id_ == "pitch") {
      const float st = v.empty() ? 0.0f : v[0], cents = v.size() > 1 ? v[1] : 0.0f;
      // a keyboard octave either side, the shifted note marked
      const float cx = r.getCentreX(), step = juce::jmin(9.0f, r.getWidth() / 50.0f);
      for (int k = -24; k <= 24; k++) {
        const float x = cx + float(k) * step;
        const bool oct = k % 12 == 0;
        g.setColour(oct ? soft : track);
        g.fillRect(x - 0.5f, r.getCentreY() - (oct ? 6.0f : 3.0f), 1.0f, oct ? 12.0f : 6.0f);
      }
      g.setColour(soft);
      g.fillRect(juce::Rectangle<float>(2, 12).withCentre({ cx, r.getCentreY() }));
      g.setColour(ink);
      g.fillRoundedRectangle(juce::Rectangle<float>(4, 18).withCentre({ cx + (st + cents / 100.0f) * step, r.getCentreY() }), 1);
    } else if (id_ == "mod") {
      const float depth = v.size() > 2 ? v[2] : 0.5f;
      juce::Path a, b;
      for (int i = 0; i <= 60; i++) {
        const float t = float(i) / 60.0f, x = r.getX() + r.getWidth() * t;
        const float ya = r.getCentreY() - std::sin(kTau * (t * 2 + phase_)) * depth * (r.getHeight() * 0.4f);
        const float yb = r.getCentreY() - std::sin(kTau * (t * 2 + phase_ + 0.25f)) * depth * (r.getHeight() * 0.4f);
        if (i == 0) { a.startNewSubPath(x, ya); b.startNewSubPath(x, yb); } else { a.lineTo(x, ya); b.lineTo(x, yb); }
      }
      g.setColour(soft.withMultipliedAlpha(0.6f)); g.strokePath(b, juce::PathStrokeType(1.0f));
      g.setColour(card_.on_ ? p.accent : soft); g.strokePath(a, juce::PathStrokeType(1.5f));
    } else if (id_ == "delay") {
      // the echoes: where they land in the next two seconds and how loud
      const float t = a_ > 0.001f ? a_ : 0.38f, fb = v.size() > 3 ? v[3] : 0.3f, mix = v.size() > 5 ? v[5] : 0.3f;
      const float span = 2.0f;
      g.setColour(ink);
      g.fillRect(r.getX(), r.getY() + 3, 2.0f, r.getHeight() - 6);
      float level = juce::jmax(0.25f, mix * 2.0f);
      for (int k = 1; k < 24; k++) {
        const float x = r.getX() + r.getWidth() * (t * float(k)) / span;
        if (x > r.getRight() - 2 || level < 0.03f) break;
        const float h = (r.getHeight() - 6) * juce::jmin(1.0f, level);
        g.setColour(ink.withMultipliedAlpha(juce::jlimit(0.3f, 1.0f, level + 0.2f)));
        g.fillRect(x, r.getBottom() - 3 - h, 2.0f, h);
        level *= juce::jmax(0.05f, fb);
      }
      reading(juce::String(juce::roundToInt(t * 1000.0f)) + " ms");
    } else if (id_ == "reverb") {
      const float decay = v.size() > 1 ? v[1] : 2.0f, pre = v.size() > 2 ? v[2] : 0.0f, mix = v.size() > 4 ? v[4] : 0.3f;
      // level in dB against time: a straight line that reaches silence (-60 dB) at the decay time
      const float span = 5.0f;
      const float x0 = r.getX() + 6 + (r.getWidth() - 6) * (pre / 1000.0f) / span;
      const float x1 = juce::jmin(r.getRight(), x0 + (r.getWidth() - 6) * decay / span);
      const float base = r.getBottom() - 3, top = r.getY() + 3 + (r.getHeight() - 6) * (1.0f - juce::jlimit(0.2f, 1.0f, 0.3f + mix));
      g.setColour(ink);
      g.fillRect(r.getX(), r.getY() + 3, 2.0f, r.getHeight() - 6);
      juce::Path path;
      path.startNewSubPath(x0, base);
      path.lineTo(x0, top);
      const float endY = x1 < x0 + (r.getWidth() - 6) * decay / span ? top + (base - top) * (x1 - x0) / ((r.getWidth() - 6) * decay / span) : base;
      path.lineTo(x1, endY);
      if (endY < base) path.lineTo(x1, base);
      path.closeSubPath();
      g.setColour(ink.withMultipliedAlpha(0.08f)); g.fillPath(path);
      g.setColour(ink); g.strokePath(path, juce::PathStrokeType(1.4f));
      reading(juce::String(decay, 1) + " s");
    } else if (id_ == "looper") {
      static const char* names[] = { "EMPTY", "ARMED", "RECORDING", "PLAYING", "OVERDUB", "STOPPED" };
      const int st = juce::jlimit(0, 5, int(m_[0]));
      const bool hot = st == 2 || st == 4;
      drawLabel(g, names[st], r.withHeight(11), juce::Justification::centredLeft, hot ? p.alert : st == 3 ? ink : soft, 8.5f, 0.1f);
      if (m_[2] > 0) reading(juce::String(m_[2], 1) + " s" + (m_[3] > 1 ? juce::String("  x") + juce::String(int(m_[3])) : juce::String()));
      bar(r.withSizeKeepingCentre(r.getWidth(), 5).translated(0, 2), st == 2 ? 1.0f : m_[1], hot ? p.alert : live);
    } else if (id_ == "tempo") {
      const int beats = juce::jlimit(1, 12, int(m_[2] > 0 ? m_[2] : 4)), beat = int(m_[1]), count = int(m_[3]);
      const float step = juce::jmin(18.0f, r.getWidth() / float(beats));
      for (int k = 0; k < beats; k++) {
        const bool now = m_[0] > 0.5f && beat >= 0 && ((beat - count) % beats + beats) % beats == k;
        const bool counting = m_[0] > 0.5f && beat < count;
        const float h = k == 0 ? 14.0f : 9.0f;                       // the one stands taller
        drawLamp(g, { r.getX() + 3 + step * float(k), r.getCentreY() + 7 - h, 5, h }, now, counting ? p.capInk : p.lamp);
      }
    } else if (id_ == "out") {
      auto l = r.withHeight(5).translated(0, 6), rr = l.translated(0, 8);
      const bool hot = c_ < 0.98f;
      bar(l.withTrimmedRight(44), dbFrac(a_, -60), live);
      bar(rr.withTrimmedRight(44), dbFrac(b_, -60), live);
      drawLabel(g, hot ? juce::String("LIM ") + number(dbOf(c_), 1) : juce::String("LIMIT"), r.withTrimmedLeft(r.getWidth() - 40).withHeight(24),
                juce::Justification::centredRight, hot ? p.alert : soft, 8.5f, 0.08f);
    }
  }

 private:
  ModuleCard& card_;
  const std::string id_;
  float a_ = 0, b_ = 0, c_ = 1, phase_ = 0;
  float m_[4] = { 0, 0, 0, 0 };
};

ModuleCard::ModuleCard(Processor& p, int slot)
    : proc_(p), slot_(slot), info_(*p.engine.slot(slot).info), s_(p.engine.slot(slot)) {
  pic_ = std::make_unique<Picture>(*this);
  addAndMakeVisible(*pic_);
  for (int k = 0; k < int(info_.params.size()); k++) {
    addAndMakeVisible(knobs_.add(new Knob(p, s_.p0 + k)));
  }
  if (!info_.presets.empty()) {
    addAndMakeVisible(preset_);
    preset_.px = 9.0f;
    preset_.onClick = [this] { choosePreset(); };
    preset_.setTooltip("Presets for this module");
  }
  const auto action = [this](const char* text, const char* tip, std::function<void()> fn) {
    auto* b = actions_.add(new Btn(text));
    b->px = 9.0f;
    b->onClick = std::move(fn);
    b->setTooltip(tip);
    addAndMakeVisible(b);
  };
  if (info_.id == "looper") {
    action("REC", "Record, then play, then overdub  [Space]", [this] { proc_.engine.command(slot_, 1); });
    action("STOP", "Stop the loop  [Enter]", [this] { proc_.engine.command(slot_, 2); });
    action("CLEAR", "Erase the loop  [Backspace]", [this] { proc_.engine.command(slot_, 3); });
  } else if (info_.id == "tempo") {
    action("START", "Metronome  [K]", [this] { proc_.engine.command(slot_, 1); });
    action("TAP", "Tap the tempo  [.]", [this] { proc_.tapTempo(); });
  }
  vals_ = proc_.moduleValues(slot_);
  refresh();
}

ModuleCard::~ModuleCard() = default;

void ModuleCard::resized() {
  auto r = getLocalBounds().reduced(kPad, kTopPad);
  auto head = r.removeFromTop(kHead);
  if (!info_.presets.empty()) {
    const int w = juce::jmin(124, head.getWidth() - 86);
    preset_.setBounds(head.removeFromRight(w).withSizeKeepingCentre(w, 20));
  }
  r.removeFromTop(3);
  auto pic = r.removeFromTop(kPic);
  for (int i = actions_.size() - 1; i >= 0; i--) {
    const int w = 46;
    actions_[i]->setBounds(pic.removeFromRight(w).withSizeKeepingCentre(w, 22));
    actions_[i]->joinL = i > 0;
    actions_[i]->joinR = i < actions_.size() - 1;
  }
  if (!actions_.isEmpty()) pic.removeFromRight(10);
  pic_->setBounds(pic);
  r.removeFromTop(8);
  const int n = knobs_.size();
  if (n == 0) return;
  const float w = juce::jmin(float(r.getWidth()) / float(n), 84.0f);
  const float x0 = float(r.getX()) + (float(r.getWidth()) - w * float(n)) * 0.5f;
  for (int i = 0; i < n; i++) knobs_[i]->setBounds(juce::Rectangle<float>(x0 + w * float(i), float(r.getY()), w, float(r.getHeight())).toNearestInt());
}

void ModuleCard::paint(juce::Graphics& g) {
  const auto& p = pal();
  drawPlate(g, getLocalBounds().toFloat(), on_ ? p.face : p.panel, kPlateR, slot_ + 1);
  auto head = getLocalBounds().reduced(kPad, kTopPad).removeFromTop(kHead).toFloat();
  const auto seam = juce::Rectangle<float>(float(kPad), float(kTopPad + kHead + 3 + kPic + 2), float(getWidth() - 2 * kPad), 2);
  if (touches(g, seam)) drawSeam(g, seam);
  if (!touches(g, head)) return;
  if (s_.on >= 0) {
    drawLamp(g, juce::Rectangle<float>(4, 13).withCentre({ head.getX() + 3, head.getCentreY() }), on_);
    head.removeFromLeft(14);
  }
  drawLabel(g, S(info_.name), head, juce::Justification::centredLeft, on_ ? p.ink : p.ink2, 12.0f, 0.12f, true);
}

void ModuleCard::mouseDown(const juce::MouseEvent& e) {
  if (s_.on >= 0 && e.y < kTopPad + kHead + 2) toggle();
}

void ModuleCard::toggle() {
  if (s_.on < 0) return;
  proc_.setValue(s_.on, on_ ? 0.0f : 1.0f);
  refresh();
}

juce::String ModuleCard::presetName() const {
  for (const auto& pr : info_.presets) {
    const std::vector<float> v = info_.presetValues(pr);
    bool same = true;
    for (size_t k = 0; k < v.size() && same; k++) {
      const auto& d = info_.params[k];
      same = std::abs(v[k] - vals_[k]) <= 1e-3f * (d.max - d.min);
    }
    if (same) return S(pr.name);
  }
  return "CUSTOM";
}

void ModuleCard::applyPreset(const gx::PresetDef& pr) {
  const std::vector<float> v = info_.presetValues(pr);
  for (size_t k = 0; k < v.size(); k++) proc_.setValue(s_.p0 + int(k), v[k]);
  if (s_.on >= 0) proc_.setValue(s_.on, 1.0f);
  refresh();
}

void ModuleCard::choosePreset() {
  juce::PopupMenu m;
  const juce::String cur = presetName();
  for (int i = 0; i < int(info_.presets.size()); i++) m.addItem(i + 1, S(info_.presets[size_t(i)].name), true, S(info_.presets[size_t(i)].name) == cur);
  m.addSeparator();
  m.addItem(1000, "Defaults");
  juce::Component::SafePointer<ModuleCard> self(this);
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&preset_).withMinimumWidth(preset_.getWidth()), [self](int r) {
    if (!self || r <= 0) return;
    if (r == 1000) {
      const std::vector<float> d = self->info_.defaults();
      for (size_t k = 0; k < d.size(); k++) self->proc_.setValue(self->s_.p0 + int(k), d[k]);
      self->refresh();
    } else self->applyPreset(self->info_.presets[size_t(r - 1)]);
  });
}

void ModuleCard::refresh() {
  const bool on = s_.on < 0 || proc_.value(s_.on) > 0.5f;
  const std::vector<float> v = proc_.moduleValues(slot_);
  const bool changed = v != vals_;
  if (changed) vals_ = v;
  if (on != on_) {
    on_ = on;
    for (auto* k : knobs_) k->setOff(!on);
    preset_.setQuiet(!on);
    repaint();
  }
  for (auto* k : knobs_) k->refresh();
  pic_->refresh(changed);
  if (!info_.presets.empty() && (changed || presetShown_.isEmpty())) {
    presetShown_ = presetName();
    preset_.setText(presetShown_ + juce::String::fromUTF8("  \xe2\x96\xbe"));
  }
  if (info_.id == "looper" && !actions_.isEmpty()) {
    const int st = int(proc_.engine.module(slot_).meter[0].load());
    static const char* next[] = { "REC", "REC", "PLAY", "DUB", "PLAY", "PLAY" };
    actions_[0]->setText(next[juce::jlimit(0, 5, st)]);
    actions_[0]->setAlert(true);
    actions_[0]->setLit(st == 2 || st == 4);
    actions_[0]->setDot(st == 1 ? 2 : 0);
  } else if (info_.id == "tempo" && !actions_.isEmpty()) {
    const bool playing = proc_.engine.module(slot_).meter[0].load() > 0.5f;
    actions_[0]->setText(playing ? "STOP" : "START");
    actions_[0]->setAccent(true);
    actions_[0]->setLit(playing);
  }
}

}  // namespace gxapp
