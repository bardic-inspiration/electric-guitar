#include "Listen.h"
#include <cmath>
#include "Editor.h"

namespace gxapp {

using gx::Heard;
using gx::Quality;

// -------------------------------------------------------------------------------------------- ear

void Ear::start(double sampleRate) {
  if (running()) return;
  rate_.store(sampleRate);
  tap_.listen(true);
  startThread(juce::Thread::Priority::low);
}

void Ear::stop() {
  tap_.listen(false);
  stopThread(1000);
}

bool Ear::latest(gx::Listening& out) {
  const std::lock_guard<std::mutex> lock(mu_);
  if (!fresh_) return false;
  out = shared_;
  fresh_ = false;
  return true;
}

void Ear::run() {
  std::vector<float> x(4096);
  tap_.skip();
  listener_.prepare(rate_.load());
  while (!threadShouldExit()) {
    if (const double r = rate_.load(); r != listener_.sampleRate()) listener_.prepare(r);
    const bool forget = clear_.exchange(false);
    if (forget) listener_.clear();
    int got = 0;
    for (int n; (n = tap_.pull(x.data(), int(x.size()))) > 0; got += n) listener_.process(x.data(), n);
    if (got > 0 || forget) {
      const std::lock_guard<std::mutex> lock(mu_);
      shared_ = listener_.state();
      fresh_ = true;
    }
    wait(15);
  }
}

// ------------------------------------------------------------------------------------------- view

namespace {
constexpr float kPi = juce::MathConstants<float>::pi;
int step(float v) { return int(v * 14 + 0.5f); }                 // brightness, coarse enough to stand still
juce::String text(const std::string& s) { return S(s); }

// The largest type that fits.
juce::Font fitted(const juce::String& s, float px, float width) {
  const juce::Font f = sans(px, true);
  const float w = juce::GlyphArrangement::getStringWidth(f, s);
  return w > width ? sans(px * width / w, true) : f;
}

juce::String nameOf(const Heard& h, const gx::Key& key) {
  switch (h.kind) {
    case Heard::Kind::Note: return text(gx::spell(h.note, key));
    case Heard::Kind::Pair: return text(gx::spell(h.note, key) + " " + gx::spell(h.second, key));
    case Heard::Kind::Chord: return text(gx::chordName(h, key));
    default: return {};
  }
}

juce::String notesOf(const Heard& h, const gx::Key& key) {
  if (h.kind != Heard::Kind::Chord) return {};
  juce::StringArray s;
  for (int i = 0; i < 12; i++) if (gx::toneMask(h.quality) >> i & 1) s.add(text(gx::spell(h.root + i, key)));
  return s.joinIntoString("  ");
}

float keyPx(float width) { return juce::jlimit(24.0f, 46.0f, width * 0.13f); }

void bar(juce::Graphics& g, juce::Rectangle<float> r, float v, juce::Colour c) {
  g.setColour(pal().lcd3.withAlpha(0.45f));
  g.fillRoundedRectangle(r, 1.5f);
  g.setColour(c);
  g.fillRoundedRectangle(r.withWidth(juce::jmax(3.0f, r.getWidth() * juce::jlimit(0.0f, 1.0f, v))), 1.5f);
}
}  // namespace

ListenView::ListenView() {
  setOpaque(false);
  start_.onLcd = useKey_.onLcd = true;
  start_.px = 12;
  addAndMakeVisible(start_);
  addChildComponent(useKey_);
  start_.onClick = [this] { if (onStart) onStart(); };
  useKey_.setTooltip("Put the band in this key");
  useKey_.onClick = [this] { if (onUseKey) onUseKey(); };
}

void ListenView::setOn(bool on) {
  if (on == on_) return;
  on_ = on;
  start_.setVisible(!on);
  setKeyButton(keyButton_);
  repaint();
}

void ListenView::resized() {
  auto r = getLocalBounds().reduced(18, 14);
  start_.setBounds(getLocalBounds().withSizeKeepingCentre(150, 34));
  for (auto& z : zone_) z = {};
  const int H = r.getHeight(), W = r.getWidth(), gap = juce::jlimit(8, 16, H / 30);
  // from the bottom: what matters least goes first when there is no room
  if (H > 400) { zone_[Neck] = r.removeFromBottom(juce::jlimit(80, 120, H / 5)); r.removeFromBottom(gap); }
  if (H > 300) { zone_[Past] = r.removeFromBottom(juce::jlimit(36, 56, H / 11)); r.removeFromBottom(gap); }
  const int row = juce::jlimit(44, 76, H / 8);
  if (W * 10 > r.getHeight() * 17) {                             // wide: the circle stands on the right, full height
    zone_[Circle] = r.removeFromRight(juce::jmin(r.getHeight(), W * 40 / 100));
    r.removeFromRight(gap * 2);
    zone_[Row] = r.removeFromBottom(row);
    r.removeFromBottom(gap);
    zone_[KeyZone] = r.removeFromRight(r.getWidth() * 44 / 100);
    zone_[Now] = r.withTrimmedRight(gap);
  } else {                                                       // tall: under the other two
    zone_[Row] = r.removeFromBottom(row);
    r.removeFromBottom(gap);
    auto top = r.removeFromTop(juce::jmax(96, r.getHeight() * 36 / 100));
    zone_[Circle] = r;
    zone_[KeyZone] = top.removeFromRight(W * 42 / 100);
    zone_[Now] = top.withTrimmedRight(gap);
  }
  const auto k = zone_[KeyZone];
  useKey_.setBounds(k.getX(), juce::jmin(k.getBottom() - 24, k.getY() + int(keyPx(float(k.getWidth())) * 1.6f) + 76), 74, 24);
  for (auto& d : drawn_) d = {};
  repaint();
}

juce::String ListenView::signature(Zone z) const {
  juce::String s;
  const auto& k = l_.key;
  s << k.index() << (l_.ringing ? "+" : "-");
  const auto heard = [&s](const Heard& h) { s << int(h.kind) << "," << h.note << "," << h.second << "," << h.root << "," << int(h.quality) << "," << h.bass << ";"; };
  switch (z) {
    case Now: heard(l_.now); break;
    case Circle: for (size_t i = 0; i < 12; i++) s << step(l_.notes[i]) << "," << step(l_.majors[i]) << "," << step(l_.minors[i]) << ";"; break;
    case KeyZone: s << step(l_.confidence * 4) << "," << l_.second.index() << "," << step(l_.secondConfidence * 4) << "," << step(l_.gathered * 4); break;
    case Row: heard(l_.now); s << l_.loops << "," << l_.loopAt << ":"; for (const auto& h : l_.loop) heard(h); break;
    case Past: if (l_.ringing) s << l_.time; break;
    default: heard(l_.now); break;
  }
  return s;
}

void ListenView::show(const gx::Listening& l) {
  l_ = l;
  setKeyButton(keyButton_);
  if (!isShowing()) return;
  for (int z = 0; z < kZones; z++) {
    const juce::String s = signature(Zone(z));
    if (s != drawn_[z]) { drawn_[z] = s; repaint(zone_[z].expanded(6)); }
  }
}

void ListenView::paint(juce::Graphics& g) {
  drawWell(g, getLocalBounds().toFloat(), pal().lcd, kPlateR);
  if (!on_) return;
  using Paint = void (ListenView::*)(juce::Graphics&, juce::Rectangle<float>);
  static constexpr Paint paints[kZones] = { &ListenView::paintNow, &ListenView::paintCircle, &ListenView::paintKey, &ListenView::paintRow, &ListenView::paintPast, &ListenView::paintNeck };
  for (int z = 0; z < kZones; z++)
    if (!zone_[z].isEmpty() && touches(g, zone_[z].toFloat().expanded(6))) (this->*paints[z])(g, zone_[z].toFloat());
}

// The one thing to read from across the room.
void ListenView::paintNow(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const juce::String name = nameOf(l_.now, l_.key), notes = notesOf(l_.now, l_.key), degree = text(gx::roman(l_.now, l_.key));
  const float h = r.getHeight();
  if (name.isEmpty()) { drawText(g, juce::String::fromUTF8("\xe2\x80\x93"), r, juce::Justification::centredLeft, p.lcd3, sans(h * 0.3f, true)); return; }
  const juce::Colour ink = l_.ringing ? p.lamp : p.lcdInk2;
  auto foot = r.removeFromBottom(h * 0.16f);
  auto head = r.removeFromTop(h * 0.2f);
  drawText(g, degree, head, juce::Justification::centredLeft, p.lcdInk, sans(h * 0.15f, true));
  drawText(g, name, r, juce::Justification::centredLeft, ink, fitted(name, h * 0.58f, r.getWidth()));
  drawText(g, notes, foot, juce::Justification::centredLeft, p.lcdInk2, fitted(notes, h * 0.09f, r.getWidth()));
}

// Majors outside, their relative minors inside, notes as beads on the rim. What was played glows; the
// chords of the key lie side by side, so the frame round them shows at a glance what belongs.
void ListenView::paintCircle(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const auto c = r.getCentre();
  const float R = juce::jmin(r.getWidth(), r.getHeight()) * 0.5f, rim = R * 0.955f, out = R * 0.89f, mid = R * 0.60f, in = R * 0.36f, half = kPi / 12;
  const auto sector = [&](float a0, float a1, float r0, float r1) {
    juce::Path q;
    q.addCentredArc(c.x, c.y, r1, r1, 0, a0, a1, true);
    q.addCentredArc(c.x, c.y, r0, r0, 0, a1, a0, false);
    q.closeSubPath();
    return q;
  };
  const auto at = [&](float a, float rad) { return juce::Point<float>(c.x + rad * std::sin(a), c.y - rad * std::cos(a)); };
  const int home = l_.key.known() ? ((l_.key.minor ? l_.key.tonic + 3 : l_.key.tonic) * 7) % 12 : -1;      // its place on the circle
  for (int i = 0; i < 12; i++) {
    const int root = (i * 7) % 12, low = (root + 9) % 12;
    const float a = float(i) * kPi / 6;
    const int away = home < 0 ? 0 : std::abs((i - home + 18) % 12 - 6);
    const bool near = home >= 0 && away <= 1;
    for (int ring = 0; ring < 2; ring++) {
      const float glow = float(step(ring ? l_.minors[size_t(low)] : l_.majors[size_t(root)])) / 14.0f;
      const float r0 = ring ? in : mid, r1 = ring ? mid : out;
      const juce::Path q = sector(a - half, a + half, r0 + 1, r1 - 1);
      g.setColour(p.lcd2.interpolatedWith(p.lamp, glow * 0.92f));
      g.fillPath(q);
      const gx::Key own{ ring ? low : root, ring == 1 };
      const juce::String name = near ? text(gx::spell(own.tonic, l_.key)) + (ring ? "m" : "") : text(gx::keyName(own)).upToFirstOccurrenceOf(" ", false, false) + (ring ? "m" : "");
      const juce::Colour ink = glow > 0.45f ? p.onLamp : near || glow > 0.15f ? p.lcdInk : home < 0 ? p.lcdInk2 : p.lcdInk2.withAlpha(0.62f);
      drawText(g, name, juce::Rectangle<float>(R * 0.4f, R * 0.2f).withCentre(at(a, (r0 + r1) * 0.5f)), juce::Justification::centred, ink, sans(R * (ring ? 0.093f : 0.125f), own == l_.key || !ring));
    }
    const float lit = float(step(l_.notes[size_t(root)])) / 14.0f;
    g.setColour(lit > 0.05f ? p.lamp.withAlpha(0.25f + 0.75f * lit) : p.lcd3.withAlpha(0.6f));
    const float d = R * (lit > 0.05f ? 0.05f : 0.028f);
    g.fillEllipse(juce::Rectangle<float>(d, d).withCentre(at(a, rim)));
  }
  if (home < 0) return;
  const float a = float(home) * kPi / 6;
  g.setColour(p.lcdInk2);
  g.strokePath(sector(a - 3 * half, a + 3 * half, in, out), juce::PathStrokeType(1.5f));
  g.setColour(p.lcdInk);
  g.strokePath(l_.key.minor ? sector(a - half, a + half, in + 1, mid) : sector(a - half, a + half, mid, out - 1), juce::PathStrokeType(3));
}

void ListenView::paintKey(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const float w = r.getWidth();
  const float px = keyPx(w);
  drawLabel(g, "Key", r.removeFromTop(14), juce::Justification::centredLeft, p.lcdInk2, 10.5f, 0.14f);
  r.removeFromTop(4);
  auto name = r.removeFromTop(px * 1.25f);
  if (!l_.key.known()) {
    const bool enough = l_.gathered >= 1;
    drawText(g, enough ? "Undecided" : "Gathering", name, juce::Justification::centredLeft, p.lcdInk2, sans(px * 0.6f, true));
    r.removeFromTop(6);
    bar(g, r.removeFromTop(4), l_.gathered, p.lcdInk2);
    return;
  }
  drawText(g, text(gx::keyName(l_.key)), name, juce::Justification::centredLeft, p.lcdInk, fitted(text(gx::keyName(l_.key)), px, w));
  r.removeFromTop(6);
  bar(g, r.removeFromTop(4), l_.confidence, p.lcdInk);
  r.removeFromTop(16);
  if (r.getHeight() < 24 || l_.secondConfidence < 0.03f) return;
  const juce::String second = "or " + text(gx::keyName(l_.second));
  drawText(g, second, r.removeFromTop(px * 0.35f + 9), juce::Justification::centredLeft, p.lcdInk2, sans(px * 0.25f + 7, true));
  r.removeFromTop(4);
  bar(g, r.removeFromTop(3), l_.secondConfidence, p.lcdInk2);
}

// The progression if one goes round, the chords of the key if not. Lit: the one being played.
void ListenView::paintRow(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const bool loop = l_.loop.size() > 1;
  const std::vector<Heard> cells = loop ? l_.loop : gx::chordsIn(l_.key);
  if (cells.empty()) return;
  const int n = int(cells.size());
  const float gap = 6;
  auto times = loop ? r.removeFromRight(r.getHeight() * 1.05f) : juce::Rectangle<float>();
  const float w = (r.getWidth() - gap * float(juce::jmax(n, 4) - 1)) / float(juce::jmax(n, 4));
  if (loop) drawText(g, juce::String::fromUTF8("\xc3\x97") + juce::String(l_.loops), times.withX(r.getX() + float(n) * (w + gap) + 6), juce::Justification::centredLeft, p.lcdInk, sans(r.getHeight() * 0.42f, true));
  for (int i = 0; i < n; i++) {
    const auto b = juce::Rectangle<float>(r.getX() + float(i) * (w + gap), r.getY(), w, r.getHeight());
    const Heard& h = cells[size_t(i)];
    const bool now = l_.ringing && (loop ? i == l_.loopAt : gx::alike(h, l_.now)), next = loop && l_.loopAt >= 0 && i == (l_.loopAt + 1) % n;
    g.setColour(now ? p.lamp : p.lcd2);
    g.fillRoundedRectangle(b, kKeyR);
    if (next) { g.setColour(p.lcdInk2); g.drawRoundedRectangle(b.reduced(0.75f), kKeyR, 1.5f); }
    const juce::String degree = text(gx::roman(h, l_.key)), name = nameOf(h, l_.key);
    const juce::Colour ink = now ? p.onLamp : loop ? p.lcdInk : p.lcdInk2;
    auto t = b.reduced(6, b.getHeight() * 0.1f);
    if (degree.isEmpty()) { drawText(g, name, t, juce::Justification::centred, ink, fitted(name, t.getHeight() * 0.5f, t.getWidth())); continue; }
    drawText(g, degree, t.removeFromTop(t.getHeight() * 0.6f), juce::Justification::centred, ink, fitted(degree, b.getHeight() * 0.36f, t.getWidth()));
    drawText(g, name, t, juce::Justification::centred, now ? p.onLamp : p.lcdInk2, fitted(name, b.getHeight() * 0.22f, t.getWidth()));
  }
}

// Time runs to the right edge and stops when you do. Chords are blocks, notes bars at their height.
void ListenView::paintPast(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  g.setColour(p.lcd3.withAlpha(0.5f));
  g.fillRect(r.withTop(r.getBottom() - 1));
  if (l_.recent.empty()) return;
  g.saveState();
  g.reduceClipRegion(r.expanded(1, 0).getSmallestIntegerContainer());
  const double end = l_.recent.back().at + l_.recent.back().length, perPx = 1.0 / juce::jlimit(18.0, 60.0, double(r.getWidth()) / 30.0);
  const unsigned scale = l_.key.scale();
  for (const auto& e : l_.recent) {
    const float x1 = r.getRight() - float((end - e.at - e.length) / perPx), x0 = juce::jmax(r.getX() - 4, r.getRight() - float((end - e.at) / perPx));
    if (x1 < r.getX()) continue;
    const bool now = &e == &l_.recent.back() && l_.ringing;
    const float age = juce::jlimit(0.35f, 1.0f, (x1 - r.getX()) / (r.getWidth() * 0.5f));
    const auto b = juce::Rectangle<float>(x0, r.getY(), juce::jmax(2.0f, x1 - x0 - 2), r.getHeight() - 4);
    if (e.what.kind == Heard::Kind::Chord) {
      g.setColour(now ? p.lamp : p.lcd2.withAlpha(age));
      g.fillRoundedRectangle(b, kKeyR);
      const juce::String name = nameOf(e.what, l_.key);
      const juce::Font f = fitted(name, b.getHeight() * 0.42f, b.getWidth() - 10);
      if (b.getWidth() > 18 && f.getHeight() > 9) drawText(g, name, b.withTrimmedLeft(6), juce::Justification::centredLeft, (now ? p.onLamp : p.lcdInk).withAlpha(now ? 1.0f : age), f);
    } else {
      for (const int n : { e.what.note, e.what.second }) {
        if (n < 0) continue;
        const bool in = scale == 0 || (scale >> (n % 12) & 1);
        const float y = b.getBottom() - 4 - (b.getHeight() - 5) * juce::jlimit(0.0f, 1.0f, float(n - 38) / 46.0f);
        g.setColour(now ? p.lamp : (in ? p.lcdInk : p.lcd3).withAlpha(age));
        g.fillRoundedRectangle(b.withY(y).withHeight(4), 1.5f);
      }
    }
  }
  g.restoreState();
}

// The scale of the key over the neck: home filled, the rest ringed, what sounds lit.
void ListenView::paintNeck(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  static constexpr int open[6] = { 64, 59, 55, 50, 45, 40 };
  constexpr int kFrets = 15;
  auto marks = r.removeFromBottom(14);
  const float row = r.getHeight() / 6, nut = r.getX() + 26, col = (r.getRight() - nut) / float(kFrets);
  const auto fretX = [&](int f) { return f == 0 ? r.getX() + 10 : nut + (float(f) - 0.5f) * col; };
  g.setColour(p.lcd3.withAlpha(0.8f));
  g.fillRect(nut - 1, r.getY() + row / 2, 3.0f, row * 5);
  g.setColour(p.lcd3.withAlpha(0.45f));
  for (int f = 1; f <= kFrets; f++) g.fillRect(nut + float(f) * col, r.getY() + row / 2, 1.0f, row * 5);
  for (int s = 0; s < 6; s++) g.fillRect(nut, r.getY() + (float(s) + 0.5f) * row, r.getRight() - nut, 1.0f);
  for (const int f : { 3, 5, 7, 9, 12, 15 }) drawText(g, juce::String(f), marks.withX(fretX(f) - 12).withWidth(24), juce::Justification::centred, p.lcdInk2, mono(10));
  const unsigned scale = l_.key.scale(), tones = l_.ringing ? l_.now.tones() : 0;
  const float d = juce::jmin(row * 0.86f, 15.0f);
  for (int s = 0; s < 6; s++)
    for (int f = 0; f <= kFrets; f++) {
      const int n = open[s] + f, pc = n % 12;
      const bool lit = l_.now.kind == Heard::Kind::Note ? l_.ringing && n == l_.now.note : (tones >> pc & 1) != 0;
      if (!lit && !(scale >> pc & 1)) continue;
      const auto dot = juce::Rectangle<float>(d, d).withCentre({ fretX(f), r.getY() + (float(s) + 0.5f) * row });
      const bool home = pc == l_.key.tonic;
      g.setColour(lit ? p.lamp : home ? p.lcdInk : p.lcd);
      g.fillEllipse(dot);
      if (!lit && !home) { g.setColour(p.lcdInk2); g.drawEllipse(dot.reduced(1), 1.2f); }
    }
}

// ----------------------------------------------------------------------------------------- window

class ListenPage::Window : public juce::DocumentWindow {
 public:
  explicit Window(ListenPage& page) : juce::DocumentWindow("Listen", pal().panel, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton), page_(page) {
    setUsingNativeTitleBar(true);
    setContentNonOwned(&view, false);
    setResizable(true, false);
    setResizeLimits(380, 300, 4000, 3000);
    if (!restoreWindowStateFromString(page_.proc_.settings().getValue("listenWindow"))) {
      const auto* screen = juce::Desktop::getInstance().getDisplays().getDisplayForRect(page.getScreenBounds());
      const auto room = screen ? screen->userBounds.toNearestInt().reduced(20, 50) : juce::Rectangle<int>(0, 0, 1280, 800);
      setBounds(room.withLeft(room.getRight() - 820).withHeight(600));      // a corner, clear of the knobs if it can be
    }
    if (page_.proc_.host == nullptr) setAlwaysOnTop(true);      // in a host it would vanish behind the project
  }
  ~Window() override {
    page_.proc_.settings().setValue("listenWindow", getWindowStateAsString());
    clearContentComponent();
  }
  void closeButtonPressed() override { juce::MessageManager::callAsync([page = juce::Component::SafePointer<ListenPage>(&page_)] { if (page) page->popOut(false); }); }
  // the panel's keys work here too
  bool keyPressed(const juce::KeyPress& k) override {
    if (k == juce::KeyPress::escapeKey) { closeButtonPressed(); return true; }
    auto* panel = page_.findParentComponentOfClass<Editor>();
    return panel != nullptr && panel->keyPressed(k);
  }
  void lookAndFeelChanged() override { juce::DocumentWindow::lookAndFeelChanged(); setBackgroundColour(pal().panel); repaint(); }
  ListenView view;

 private:
  ListenPage& page_;
};

// ------------------------------------------------------------------------------------------- page

ListenPage::ListenPage(Processor& p) : proc_(p), ear_(p.engine.listenTap()) {
  for (auto* b : { &switch_, &clear_, &windowBtn_ }) addAndMakeVisible(*b);
  addAndMakeVisible(view_);
  switch_.setAccent(true);
  switch_.setTooltip("Stop listening");
  clear_.setTooltip("Forget what was heard");
  windowBtn_.setTooltip("In a window beside the panel");
  switch_.onClick = [this] { setOn(false); };
  clear_.onClick = [this] { ear_.clear(); };
  windowBtn_.onClick = [this] { popOut(!poppedOut()); };
  wire(view_);
  setOn(proc_.settings().getBoolValue("listen", false), false);
}

ListenPage::~ListenPage() {
  window_.reset();
  ear_.stop();
}

void ListenPage::wire(ListenView& v) {
  v.onStart = [this] { setOn(true); };
  v.onUseKey = [this] { if (onUseKey && l_.key.known()) onUseKey(l_.key.tonic, l_.key.minor); };
}

void ListenPage::setOn(bool on, bool remember) {
  if (on) ear_.start(proc_.blockRate()); else ear_.stop();
  if (remember) proc_.settings().setValue("listen", on);
  switch_.setLit(on);
  switch_.setVisible(on);                       // off, the way in is in the middle of the page
  clear_.setVisible(on);
  view_.setOn(on);
  if (window_) window_->view.setOn(on);
}

void ListenPage::popOut(bool out) {
  if (out == poppedOut()) return;
  if (out) {
    window_ = std::make_unique<Window>(*this);
    wire(window_->view);
    window_->view.setOn(on());
    window_->view.show(l_);
    window_->setVisible(true);
    if (auto* panel = findParentComponentOfClass<Editor>()) panel->showListen(false);      // back to the knobs
  } else window_.reset();
  windowBtn_.setLit(out);
}

juce::Component* ListenPage::windowView() { return window_ ? &window_->view : nullptr; }

void ListenPage::refresh() {
  ear_.setRate(proc_.blockRate());
  view_.setKeyButton(onUseKey != nullptr);
  if (window_) window_->view.setKeyButton(onUseKey != nullptr);
  if (!ear_.latest(l_)) return;
  view_.show(l_);
  if (window_) window_->view.show(l_);
}

void ListenPage::lookAndFeelChanged() { repaint(); }

void ListenPage::resized() {
  auto r = getLocalBounds().reduced(16, 12);
  auto head = r.removeFromTop(26);
  switch_.setBounds(head.removeFromRight(54));
  head.removeFromRight(6);
  clear_.setBounds(head.removeFromRight(54));
  head.removeFromRight(6);
  windowBtn_.setBounds(head.removeFromRight(62));
  r.removeFromTop(8);
  view_.setBounds(r);
}

void ListenPage::paint(juce::Graphics& g) {
  drawSheet(g, getLocalBounds());
  drawLabel(g, "Listen", getLocalBounds().reduced(16, 12).removeFromTop(26).toFloat(), juce::Justification::centredLeft, pal().ink, 12.0f, 0.12f, true);
}

}  // namespace gxapp
