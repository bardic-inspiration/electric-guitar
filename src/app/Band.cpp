#include "Band.h"
#include <cmath>
#include "band/patterns.h"

namespace gxapp {
namespace band = gx::band;

namespace {
constexpr int kGap = 3;                          // between neighbouring keys, as between the plates
std::vector<PickGrid::Item> bassItems() {
  std::vector<PickGrid::Item> v;
  for (const auto& b : band::basses()) v.push_back({ S(b.name), {}, b.energy });
  return v;
}
std::vector<PickGrid::Item> beatItems() {
  std::vector<PickGrid::Item> v;
  for (const auto& b : band::beats()) v.push_back({ S(b.name), juce::String(juce::roundToInt(b.bpm)), b.energy });
  return v;
}
std::vector<PickGrid::Item> styleItems() {
  std::vector<PickGrid::Item> v;
  for (const auto& s : band::styles()) v.push_back({ S(s.name), {}, 0 });
  return v;
}
std::vector<PickGrid::Item> chordItems(bool minor) {
  std::vector<PickGrid::Item> v;
  for (const auto& p : band::progressions()) v.push_back({ p.bars(minor) > 4 ? S(p.name) : S(minor ? p.minor : p.major).replace("b", juce::String::fromUTF8("\xe2\x99\xad")).replace("o", juce::String::fromUTF8("\xc2\xb0")).replace(" ", "  "), {}, 0 });
  return v;
}
}  // namespace

// ---------------------------------------------------------------------------------------- choices

juce::Rectangle<float> PickGrid::box(int i) const {
  const int n = int(items_.size()), rows = (n + cols_ - 1) / cols_;
  const int col = down_ ? i / rows : i % cols_, row = down_ ? i % rows : i / cols_;
  const float gap = float(kGap), w = (float(getWidth()) + gap) / float(cols_), h = (float(getHeight()) + gap) / float(rows);
  return { float(col) * w, float(row) * h, w - gap, h - gap };
}

int PickGrid::at(juce::Point<int> p) const {
  for (int i = 0; i < int(items_.size()); i++)
    if (box(i).contains(p.toFloat())) return i;
  return -1;
}

void PickGrid::mouseMove(const juce::MouseEvent& e) {
  const int i = at(e.getPosition());
  if (i == hover_) return;
  hover_ = i;
  setTooltip(i >= 0 && tip ? tip(i) : juce::String());
  setMouseCursor(i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
  repaint();
}

void PickGrid::paint(juce::Graphics& g) {
  const auto& p = pal();
  for (int i = 0; i < int(items_.size()); i++) {
    const Item& it = items_[size_t(i)];
    const auto b = box(i).reduced(0.5f);
    if (!touches(g, b)) continue;
    const bool live = i == sounding_, on = i == chosen_ && (sounding_ < 0 || live), next = i == chosen_ && !on;
    g.setColour(on ? p.sel : i == hover_ ? p.key.interpolatedWith(p.ink, 0.12f) : p.key);
    g.fillRoundedRectangle(b, kKeyR);
    g.setColour(next ? p.sel : p.line2);
    g.drawRoundedRectangle(b.reduced(next ? 0.5f : 0.0f), kKeyR, next ? 2.0f : 1.0f);
    const juce::Colour ink = on ? p.onSel : p.ink, soft = on ? p.onSel.withAlpha(0.75f) : p.ink2;
    auto in = b.reduced(down_ ? 9.0f : 3.0f, 0);
    if (it.energy > 0) {                        // how hard it hits; the lamp stands in for it while it plays
      auto bar = in.removeFromLeft(28).withSizeKeepingCentre(28, 9);
      if (live) drawLamp(g, juce::Rectangle<float>(4, 13).withCentre({ bar.getX() + 8, bar.getCentreY() }), true, on ? p.onSel : p.lamp);
      else
        for (int k = 0; k < 5; k++) {
          const float h = 3.0f + 1.5f * float(k);
          g.setColour(k * 2 < it.energy ? soft : soft.withMultipliedAlpha(0.28f));
          g.fillRect(bar.getX() + float(k) * 4.0f, bar.getBottom() - h, 2.5f, h);
        }
    }
    if (it.side.isNotEmpty()) drawText(g, it.side, in.removeFromRight(24), juce::Justification::centredRight, soft, mono(10.0f));
    drawText(g, it.name, in, it.energy > 0 ? juce::Justification::centredLeft : juce::Justification::centred, ink, mono(px_, on));
  }
}

// ---------------------------------------------------------------------------------------- display

BandDisplay::BandDisplay(Processor& p) : proc_(p), slot_(p.engine.slotIndex("band")) { setInterceptsMouseClicks(false, false); }

void BandDisplay::refresh(bool visible) {
  std::vector<float> now;
  for (int k = 0; k < 9; k++) now.push_back(meter(k));
  for (const char* id : { "band.beat", "band.bass", "band.prog", "band.key", "band.scale", "tempo.beats", "tempo.bpm" }) now.push_back(proc_.value(id));
  if (now == seen_) return;
  seen_ = now;
  if (visible) repaint();
}

void BandDisplay::paint(juce::Graphics& g) {
  const auto& p = pal();
  auto r = getLocalBounds().toFloat();
  drawWell(g, r, p.lcd, kPlateR);
  r = r.reduced(14, 10);

  const auto pick = [this](const char* id, int n) { return juce::jlimit(0, n - 1, int(std::lround(proc_.value(id)))); };
  const int state = int(meter(0));
  const bool going = state > 0 && meter(3) >= 0;
  const auto& beat = band::beats()[size_t(going ? int(meter(3)) : pick("band.beat", int(band::beats().size())))];
  const auto& bass = band::basses()[size_t(going ? int(meter(4)) : pick("band.bass", int(band::basses().size())))];
  const bool heard = going && meter(8) >= 0;                                // chords wait for the bar line too: show what sounds
  const int harmony = heard ? int(meter(8)) : (pick("band.prog", int(band::progressions().size())) * 12 + pick("band.key", 12)) * 2 + (proc_.value("band.scale") > 0.5f ? 1 : 0);
  const auto& prog = band::progressions()[size_t(harmony / 24)];
  const int key = harmony / 2 % 12;
  const bool minor = harmony % 2 == 1, count = state > 0 && !going;
  const int beatsPerBar = juce::jlimit(1, 12, int(std::lround(proc_.value("tempo.beats"))));
  const int packed = going ? int(meter(2)) : 0, drumBar = packed % 64, bassBar = packed / 64, progBar = going ? int(meter(5)) : 0;
  const int here = drumBar % 2;                                             // which of the two bars on show is playing
  const float pos = state == 2 ? juce::jlimit(0.0f, float(beatsPerBar), meter(1)) : -1;

  // what is on
  auto top = r.removeFromTop(13);
  drawLabel(g, S(beat.name) + "   +   " + S(bass.name), top, juce::Justification::centredLeft, p.lcdInk, 11.0f, 0.10f, true);
  const juce::String right = count && meter(1) < 0 ? "count " + juce::String(int(std::ceil(-double(meter(1))))) : count ? juce::String("next bar") : going && meter(7) > 0.5f ? juce::String("fill") : juce::String();
  const juce::String tempo = juce::String(juce::roundToInt(state > 0 ? meter(6) : proc_.value("tempo.bpm"))) + " bpm";
  drawLabel(g, tempo, top, juce::Justification::centredRight, p.lcdInk2, 10.5f, 0.06f);
  drawLabel(g, right, top.withTrimmedRight(70), juce::Justification::centredRight, p.lamp, 10.5f, 0.10f, true);

  // the chords: a line under each fills as its bar goes by
  r.removeFromTop(7);
  auto row = r.removeFromTop(27);
  const auto& ch = prog.chords[minor ? 1 : 0];
  const int bars = prog.bars(minor);
  const float cw = (row.getWidth() + 4) / float(bars);
  for (int b = 0; b < bars; b++) {
    const auto box = row.withX(row.getX() + cw * float(b)).withWidth(cw - 4);
    const bool on = state == 2 && progBar % bars == b;
    const auto line = box.withTop(box.getBottom() - 3);
    g.setColour(p.lcd3.withAlpha(0.45f));
    g.fillRoundedRectangle(line, 1.5f);
    if (on) { g.setColour(p.lamp); g.fillRoundedRectangle(line.withWidth(juce::jmax(3.0f, line.getWidth() * pos / float(beatsPerBar))), 1.5f); }
    const band::Chord &a = ch[size_t(b) * 2], &c = ch[size_t(b) * 2 + 1];
    juce::String text = S(band::chordName(key, minor, a));
    if (a.root != c.root) text << " " << S(band::chordName(key, minor, c));
    drawText(g, text, box.withTrimmedBottom(5), juce::Justification::centredLeft, on ? p.lamp : p.lcdInk, mono(bars > 8 ? 14.0f : 17.0f, true));
  }

  // two bars of the pattern
  r.removeFromTop(8);
  auto labels = r.removeFromLeft(44);
  const int steps = beatsPerBar * 4 * 2;
  const float sw = r.getWidth() / float(steps), bassH = 34, laneH = (r.getHeight() - bassH) / 3;
  static const char* const lane[] = { "Cym", "Snare", "Kick", "Bass" };
  for (int k = 0; k < 4; k++)
    drawLabel(g, lane[k], { labels.getX(), r.getY() + laneH * float(k), 42, k < 3 ? laneH : bassH }, juce::Justification::centredLeft, p.lcdInk2, 9.5f, 0.06f);
  for (int s = 0; s <= steps; s += 4) {
    g.setColour(p.lcd3.withAlpha(s % (beatsPerBar * 4) == 0 ? 0.95f : 0.45f));
    g.fillRect(r.getX() + sw * float(s) - (s == steps ? 1.0f : 0.0f), r.getY(), 1.0f, r.getHeight());
  }
  const float head = pos >= 0 ? (float(here * beatsPerBar) + pos) * 4 : -10.0f;
  if (pos >= 0) { g.setColour(p.lamp.withAlpha(0.22f)); g.fillRect(r.getX() + sw * std::floor(head), r.getY(), sw, r.getHeight()); }

  for (int b = 0; b < 2; b++) {
    for (int q = 0; q < beatsPerBar; q++) {
      const int column = (b * beatsPerBar + q) * 4;
      const int patternBar = drumBar - here + b, pb = (patternBar % beat.pat.bars) * 4 + q % 4;
      for (int i = beat.pat.first[size_t(pb)]; i < beat.pat.first[size_t(pb) + 1]; i++) {
        const auto& h = beat.pat.hits[size_t(i)];
        const bool snare = h.inst == band::Snare || h.inst == band::Rim || h.inst == band::Clap || h.inst == band::Swish;
        const bool low = h.inst == band::Kick || h.inst == band::TomHi || h.inst == band::TomMid || h.inst == band::TomLo;
        const float x = r.getX() + sw * (float(column) + h.at - 4.0f * float(pb)), hh = (laneH - 5) * (0.25f + 0.75f * float(h.vel) / 9);
        const float y = r.getY() + laneH * (low ? 3.0f : snare ? 2.0f : 1.0f) - 2;
        const float age = head - (float(column) + h.at - 4.0f * float(pb));
        g.setColour(age >= 0 && age < 1.6f ? p.lamp : p.lcdInk.withAlpha(0.35f + 0.65f * float(h.vel) / 9));
        g.fillRoundedRectangle(x + 2, y - hh, juce::jmin(7.0f, sw - 3), hh, 1.5f);
      }
      const auto& line = bass.in(minor);
      const int bassNow = juce::jmax(0, bassBar + b - here), lb = (bassNow % line.bars) * 4 + q % 4;
      const int chordBar = ((progBar + b - here) % bars + bars) % bars, half = q >= 2 ? 1 : 0;
      const band::Chord &now = ch[size_t(chordBar * 2 + half)], &next = half ? ch[size_t((chordBar + 1) % bars) * 2] : ch[size_t(chordBar) * 2 + 1];
      for (int i = line.first[size_t(lb)]; i < line.first[size_t(lb) + 1]; i++) {
        const auto& n = line.notes[size_t(i)];
        const int midi = band::noteFor(bass, n, key, minor, now, next);
        const float at = float(column) + n.at - 4.0f * float(lb), x = r.getX() + sw * at;
        const float w = juce::jmin(sw * n.len, r.getRight() - x) - 2, y = r.getBottom() - 6 - (bassH - 11) * float(midi - band::kLowest) / float(band::kHighest - band::kLowest);
        g.setColour(n.kind == 'x' ? p.lcdInk2 : head >= at && head < at + n.len ? p.lamp : p.lcdInk.withAlpha(0.45f + 0.55f * float(n.vel) / 9));
        g.fillRoundedRectangle(x + 2, y, n.kind == 'x' ? 4.0f : juce::jmax(4.0f, w), 4, 2);
      }
    }
  }
}

// ------------------------------------------------------------------------------------------- page

BandPage::BandPage(Processor& p)
    : proc_(p), slot_(p.engine.slotIndex("band")), display_(p), styles_(styleItems(), 11, false, 11.5f), beats_(beatItems(), 3, true, 12.0f),
      basses_(bassItems(), 3, true, 12.0f), chords_(chordItems(false), 7, false, 11.5f) {
  for (juce::Component* c : std::initializer_list<juce::Component*>{ &display_, &play_, &tap_, &drumsOn_, &bassOn_, &major_, &minor_, &styles_, &beats_, &basses_, &chords_ }) addAndMakeVisible(c);
  play_.px = 17;
  tap_.px = drumsOn_.px = bassOn_.px = major_.px = minor_.px = 11;
  play_.setAccent(true);
  play_.setTooltip("Play or stop, with the metronome's count-in  [Shift+G]");
  play_.onClick = [this] { toggle(); };
  tap_.setTooltip("Tap the tempo  [.]");
  tap_.onClick = [this] { bpmNext_ = 0; proc_.tapTempo(); };
  drumsOn_.onClick = [this] { proc_.setValue("band.drumson", proc_.value("band.drumson") > 0.5f ? 0.0f : 1.0f); };
  bassOn_.onClick = [this] { proc_.setValue("band.basson", proc_.value("band.basson") > 0.5f ? 0.0f : 1.0f); };
  drumsOn_.setTooltip("Drums on or off");
  bassOn_.setTooltip("Bass on or off");
  major_.onClick = [this] { proc_.setValue("band.scale", 0); };
  minor_.onClick = [this] { proc_.setValue("band.scale", 1); };
  const auto& keyDef = *p.engine.param(p.engine.paramIndex("band.key")).def;
  for (int k = 0; k < 12; k++) {
    auto* b = keys_.add(new Btn(S(keyDef.opts[size_t(k)])));
    b->px = 12.5f;
    b->joinL = k > 0; b->joinR = k < 11;
    b->onClick = [this, k] { proc_.setValue("band.key", float(k)); };
    addAndMakeVisible(b);
  }
  styles_.onPick = [this](int i) { pickStyle(i); };
  styles_.tip = [](int i) { return S(band::styles()[size_t(i)].feel); };
  chords_.tip = [](int i) { return S(band::progressions()[size_t(i)].name); };
  beats_.onPick = [this](int i) { proc_.setValue("band.beat", float(i)); };
  basses_.onPick = [this](int i) { proc_.setValue("band.bass", float(i)); };
  chords_.onPick = [this](int i) { proc_.setValue("band.prog", float(i)); };
  for (const char* id : { "tempo.bpm", "tempo.count", "band.fill", "band.click", "band.drumlevel", "band.kit", "band.basslevel", "band.tone" })
    addAndMakeVisible(knobs_.add(new Knob(p, p.engine.paramIndex(id))));
}

bool BandPage::playing() const { return proc_.engine.module(slot_).meter[0].load(std::memory_order_relaxed) > 0.5f; }
void BandPage::toggle() { proc_.engine.command(slot_, 1); }

void BandPage::useKey(int tonic, bool minor) {
  proc_.setValue("band.key", float(((tonic % 12) + 12) % 12));
  proc_.setValue("band.scale", minor ? 1.0f : 0.0f);
}

void BandPage::pickStyle(int i) {
  const auto& s = band::styles()[size_t(i)];
  proc_.setValue("band.beat", float(s.beat));
  proc_.setValue("band.bass", float(s.bass));
  proc_.setValue("band.prog", float(s.prog));
  proc_.setValue("band.kit", 0);
  proc_.setValue("band.tone", 0);
  const auto& m = proc_.engine.module(slot_).meter;
  if (m[0].load() > 1.5f) { bpmNext_ = s.bpm; bpmWas_ = proc_.value("tempo.bpm"); pos_ = m[1].load(); }      // the tempo changes with the beat, on the bar line
  else { bpmNext_ = 0; proc_.setValue("tempo.bpm", s.bpm); }
}

void BandPage::refresh() {
  const auto& m = proc_.engine.module(slot_).meter;
  const auto get = [&m](int k) { return int(m[size_t(k)].load(std::memory_order_relaxed)); };
  if (bpmNext_ > 0 && proc_.value("tempo.bpm") != bpmWas_) bpmNext_ = 0;       // set by hand since: that one stands
  if (bpmNext_ > 0) {
    const float pos = m[1].load();
    if (get(0) != 2 || pos < pos_) { proc_.setValue("tempo.bpm", bpmNext_); bpmNext_ = 0; }
    pos_ = pos;
  }
  display_.refresh(isVisible());
  if (!isVisible()) return;
  const bool on = playing(), minor = proc_.value("band.scale") > 0.5f;
  play_.setLit(on);
  play_.setText(on ? "Stop" : "Play");
  const int beat = choice("band.beat"), bass = choice("band.bass"), prog = choice("band.prog");
  beats_.show(beat, on ? get(3) : -1);
  basses_.show(bass, on ? get(4) : -1);
  chords_.show(prog, -1);
  int style = -1;
  for (int i = 0; i < int(band::styles().size()); i++) {
    const auto& s = band::styles()[size_t(i)];
    if (s.beat == beat && s.bass == bass && s.prog == prog) style = i;
  }
  styles_.show(style, -1);
  if (minor != wasMinor_) { wasMinor_ = minor; chords_.setItems(chordItems(minor)); }
  for (int k = 0; k < 12; k++) keys_[k]->setLit(k == choice("band.key"));
  major_.setLit(!minor); minor_.setLit(minor);
  drumsOn_.setLit(proc_.value("band.drumson") > 0.5f);
  bassOn_.setLit(proc_.value("band.basson") > 0.5f);
  for (auto* k : knobs_) k->refresh();
}

void BandPage::resized() {
  auto r = getLocalBounds().reduced(14, 13);
  auto top = r.removeFromTop(170);
  auto left = top.removeFromLeft(184);
  play_.setBounds(left.removeFromTop(54));
  left.removeFromTop(9);
  auto knobs = left.removeFromTop(74);
  for (int k = 0; k < 4; k++) knobs_[k]->setBounds(knobs.removeFromLeft(46));
  left.removeFromTop(5);
  tap_.setBounds(left);
  top.removeFromLeft(14);
  display_.setBounds(top);
  r.removeFromTop(13);
  styles_.setBounds(r.removeFromTop(57));
  r.removeFromTop(13);

  auto foot = r.removeFromBottom(57);
  auto keyRow = foot.removeFromLeft(foot.getWidth() / 2 - 12);
  foot.removeFromLeft(24);
  chords_.setBounds(foot);
  auto modes = keyRow.removeFromRight(76);
  major_.setBounds(modes.removeFromTop(27));
  modes.removeFromTop(kGap);
  minor_.setBounds(modes);
  keyRow.removeFromRight(8);
  const float kw = float(keyRow.getWidth()) / 12.0f;
  for (int k = 0; k < 12; k++) {
    const int x0 = keyRow.getX() + juce::roundToInt(kw * float(k)), x1 = keyRow.getX() + juce::roundToInt(kw * float(k + 1));
    keys_[k]->setBounds(x0, keyRow.getY(), x1 - x0, keyRow.getHeight());
  }
  r.removeFromBottom(13);

  auto drums = r.removeFromLeft(r.getWidth() / 2 - 12);
  r.removeFromLeft(24);
  const auto half = [this](juce::Rectangle<int> a, Btn& on, PickGrid& list, int knob, juce::Rectangle<int>& head) {
    auto side = a.removeFromLeft(72);
    on.setBounds(side.removeFromTop(27));
    side.removeFromTop(16);
    knobs_[knob]->setBounds(side.removeFromTop(74));
    side.removeFromTop(12);
    knobs_[knob + 1]->setBounds(side.removeFromTop(74));
    a.removeFromLeft(14);
    head = a.removeFromTop(16);
    list.setBounds(a);
  };
  half(drums, drumsOn_, beats_, 4, drumHead_);
  half(r, bassOn_, basses_, 6, bassHead_);
}

void BandPage::paint(juce::Graphics& g) {
  const auto& p = pal();
  drawSheet(g, getLocalBounds());
  for (const auto& h : { drumHead_, bassHead_ }) {          // the lists run from gentle to punchy
    const auto a = h.toFloat().withTrimmedBottom(5);
    drawLabel(g, "Gentle", a, juce::Justification::centredLeft, p.ink2, 9.5f, 0.12f);
    drawLabel(g, "Punchy", a, juce::Justification::centredRight, p.ink2, 9.5f, 0.12f);
    drawSeam(g, { a.getX() + 48, a.getCentreY() - 1, a.getWidth() - 96, 2 });
  }
}

}  // namespace gxapp
