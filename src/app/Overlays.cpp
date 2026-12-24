#include "Overlays.h"
#include <cmath>
#include "log.h"

namespace gxapp {

namespace {
void sheet(juce::Graphics& g, juce::Rectangle<int> bounds) {
  const auto& p = pal();
  g.setColour(p.panel);
  g.fillRoundedRectangle(bounds.toFloat(), 8);
  g.setColour(p.line2);
  g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), 8, 1);
}
}  // namespace

// ---------------------------------------------------------------------------------- patch browser

PatchBrowser::PatchBrowser(Processor& p) : proc_(p) { sync(); }

void PatchBrowser::sync() {
  banks_.clear();
  for (const auto& b : proc_.bank.banks()) banks_.add(S(b));
  const int cur = proc_.patch();
  if (bank_.isEmpty() || !banks_.contains(bank_)) bank_ = cur >= 0 ? S(proc_.bank.at(cur).bank) : (banks_.isEmpty() ? juce::String() : banks_[0]);
  layout();
  repaint();
}

void PatchBrowser::layout() {
  auto r = getLocalBounds().reduced(14);
  r.removeFromTop(26);
  auto left = r.removeFromLeft(188);
  r.removeFromLeft(14);
  tiles_ = r;
  bankBox_.clear();
  const int bh = juce::jmin(30, juce::jmax(20, left.getHeight() / juce::jmax(1, banks_.size())));
  for (int i = 0; i < banks_.size(); i++) bankBox_.push_back(left.removeFromTop(bh).reduced(0, 1));
  shown_.clear();
  for (int i = 0; i < proc_.bank.size(); i++)
    if (S(proc_.bank.at(i).bank) == bank_) shown_.push_back(i);
  tile_.clear();
  const int cols = 3, gap = 8, h = 82;
  const int w = (tiles_.getWidth() - gap * (cols - 1)) / cols;
  for (int k = 0; k < int(shown_.size()); k++)
    tile_.push_back({ tiles_.getX() + (k % cols) * (w + gap), tiles_.getY() + (k / cols) * (h + gap), w, h });
  contentH_ = ((int(shown_.size()) + cols - 1) / cols) * (h + gap);
  scroll_ = juce::jlimit(0, juce::jmax(0, contentH_ - tiles_.getHeight()), scroll_);
}

int PatchBrowser::tileAt(juce::Point<int> pt) const {
  if (!tiles_.contains(pt)) return -1;
  for (size_t k = 0; k < tile_.size(); k++)
    if (tile_[k].translated(0, -scroll_).contains(pt)) return int(k);
  return -1;
}

void PatchBrowser::paint(juce::Graphics& g) {
  const auto& p = pal();
  sheet(g, getLocalBounds());
  auto head = getLocalBounds().reduced(14).removeFromTop(20).toFloat();
  drawLabel(g, "Patches", head, juce::Justification::centredLeft, p.ink, 10.5f, 0.14f, true);
  drawLabel(g, "click to audition   double-click or Esc to close   1-9 picks from this bank", head, juce::Justification::centredRight, p.ink2, 8.5f, 0.08f);

  for (int i = 0; i < banks_.size(); i++) {
    auto b = bankBox_[size_t(i)].toFloat();
    const bool sel = banks_[i] == bank_;
    if (sel) { g.setColour(p.ink); g.fillRoundedRectangle(b, 4); }
    int count = 0;
    for (int k = 0; k < proc_.bank.size(); k++) count += S(proc_.bank.at(k).bank) == banks_[i] ? 1 : 0;
    drawLabel(g, banks_[i], b.reduced(10, 0), juce::Justification::centredLeft, sel ? p.panel : p.ink, 9.5f, 0.08f, sel);
    drawLabel(g, juce::String(count), b.reduced(10, 0), juce::Justification::centredRight, sel ? p.panel.withAlpha(0.7f) : p.ink2, 8.5f, 0.0f);
  }

  g.saveState();
  g.reduceClipRegion(tiles_);
  for (size_t k = 0; k < tile_.size(); k++) {
    const auto& patch = proc_.bank.at(shown_[k]);
    auto t = tile_[k].translated(0, -scroll_).toFloat();
    const bool sel = shown_[k] == proc_.patch(), hover = hover_ == int(k);
    g.setColour(sel ? p.face : p.panel);
    g.fillRoundedRectangle(t, 6);
    g.setColour(sel ? p.accent : hover ? p.ink : p.line2);
    g.drawRoundedRectangle(t.reduced(0.5f), 6, sel ? 1.5f : 1.0f);
    auto in = t.reduced(11, 8);
    auto top = in.removeFromTop(18);
    if (k < 10) drawText(g, juce::String(int((k + 1) % 10)), top.removeFromRight(14), juce::Justification::centredRight, p.ink2.withAlpha(0.7f), mono(9));
    if (patch.hasB) drawLabel(g, "A/B", top.removeFromRight(28), juce::Justification::centredRight, p.accent, 8.0f, 0.08f, true);
    if (patch.user) drawLabel(g, "del", top.removeFromRight(28), juce::Justification::centredRight, hover ? p.ink : p.ink2, 8.0f, 0.08f);
    drawText(g, S(patch.name), top, juce::Justification::centredLeft, p.ink, sans(13.5f, true));
    g.setColour(p.ink2);
    g.setFont(mono(9));
    g.drawFittedText(S(patch.note), in.withTrimmedTop(3).toNearestInt(), juce::Justification::topLeft, 3, 1.0f);
  }
  g.restoreState();
}

void PatchBrowser::mouseDown(const juce::MouseEvent& e) {
  for (int i = 0; i < banks_.size(); i++)
    if (bankBox_[size_t(i)].contains(e.getPosition())) { bank_ = banks_[i]; scroll_ = 0; layout(); repaint(); return; }
  const int k = tileAt(e.getPosition());
  if (k < 0) return;
  const int index = shown_[size_t(k)];
  const auto t = tile_[size_t(k)].translated(0, -scroll_);
  if (proc_.bank.at(index).user && e.y < t.getY() + 26 && e.x > t.getRight() - 70 && e.x < t.getRight() - 24) {
    const juce::String name = S(proc_.bank.at(index).name);
    juce::Component::SafePointer<PatchBrowser> self(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                     .withIconType(juce::MessageBoxIconType::NoIcon)
                                     .withTitle("Delete patch")
                                     .withMessage("Delete \"" + name + "\"?")
                                     .withButton("Delete", 1)
                                     .withButton("Cancel", 0)
                                     .withAssociatedComponent(this),
                                 [self, name](int r) {
                                   if (!self || r != 1) return;
                                   const int i = self->proc_.bank.find(U(name));
                                   if (i >= 0) self->proc_.deleteUserPatch(i);
                                   self->sync();
                                 });
    return;
  }
  proc_.selectPatch(index);
  repaint();
}

void PatchBrowser::mouseDoubleClick(const juce::MouseEvent& e) {
  if (tileAt(e.getPosition()) >= 0 && onClose) onClose();
}

void PatchBrowser::mouseMove(const juce::MouseEvent& e) {
  const int k = tileAt(e.getPosition());
  if (k != hover_) { hover_ = k; repaint(); }
}

void PatchBrowser::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
  scroll_ = juce::jlimit(0, juce::jmax(0, contentH_ - tiles_.getHeight()), scroll_ - int(w.deltaY * 240.0f));
  repaint();
}

// ------------------------------------------------------------------------------------ diagnostics

Diagnostics::Diagnostics(Processor& p) : proc_(p) {
  for (auto* b : { &measure_, &reset_, &copy_, &folder_ }) addAndMakeVisible(*b);
  measure_.setTooltip("Plays clicks and listens for them. Patch an output of the interface into the guitar input first.");
  measure_.onClick = [this] {
    proc_.engine.probe().start();
    measuring_ = true;
    measureNote_ = "listening for the click...";
  };
  reset_.onClick = [this] { proc_.engine.perf().clearPeaks(); };
  copy_.onClick = [this] {
    juce::String text = proc_.report() + "\n";
    for (const auto& l : gx::Log::get().tail(120)) text << S(l) << "\n";
    juce::SystemClipboard::copyTextToClipboard(text);
    copy_.setText("Copied");
  };
  folder_.onClick = [] { Processor::dataDir().getChildFile("logs").revealToUser(); };
  static const char* names[] = { "Error", "Warn", "Info", "Debug" };
  for (int i = 0; i < 4; i++) {
    auto* b = levels_.add(new Btn(names[i]));
    b->px = 8.5f;
    b->onClick = [i] { gx::Log::get().setLevel(gx::LogLevel(i)); };
    addAndMakeVisible(b);
  }
}

void Diagnostics::visibilityChanged() {
  proc_.engine.setProfiling(isVisible());
  if (isVisible()) { copy_.setText("Copy report"); tick_ = 0; refresh(); }
}

void Diagnostics::resized() {
  auto r = getLocalBounds().reduced(14);
  auto row = r.removeFromBottom(24);
  for (auto* b : { &measure_, &reset_, &copy_, &folder_ }) { b->setBounds(row.removeFromLeft(b == &measure_ ? 150 : 118)); row.removeFromLeft(6); }
  for (int i = levels_.size() - 1; i >= 0; i--) { levels_[i]->setBounds(row.removeFromRight(52)); row.removeFromRight(2); }
}

void Diagnostics::refresh() {
  if (!isVisible()) return;
  if (measuring_ && proc_.engine.probe().done()) {
    measuring_ = false;
    const auto res = proc_.engine.probe().result();
    measureNote_ = res.valid ? juce::String() : juce::String("no click came back: connect an output to the input and try again");
    if (res.valid) gx::logf(gx::LogLevel::Info, "latency", "loopback: %.2f ms (%.1f samples, spread %.1f)", res.ms, res.samples, res.spreadSamples);
  }
  if (tick_++ % 10 != 0) return;
  report_ = proc_.report();
  log_ = gx::Log::get().tail(40);
  const int level = int(gx::Log::get().level());
  for (int i = 0; i < levels_.size(); i++) levels_[i]->setLit(i == level);
  repaint();
}

void Diagnostics::paint(juce::Graphics& g) {
  const auto& p = pal();
  sheet(g, getLocalBounds());
  auto r = getLocalBounds().reduced(14).toFloat();
  auto head = r.removeFromTop(20);
  drawLabel(g, "Diagnostics", head, juce::Justification::centredLeft, p.ink, 10.5f, 0.14f, true);
  drawLabel(g, "Esc to close", head, juce::Justification::centredRight, p.ink2, 8.5f, 0.08f);
  r.removeFromBottom(34);
  drawLabel(g, "log level", { r.getRight() - 300, r.getBottom() + 8, 80, 24 }, juce::Justification::centredRight, p.ink2, 8.5f);
  if (measureNote_.isNotEmpty()) drawLabel(g, measureNote_, { r.getX(), r.getBottom() - 4, 600, 12 }, juce::Justification::centredLeft, p.accent, 8.5f, 0.06f);
  r.removeFromTop(6);
  r.removeFromBottom(12);

  auto left = r.removeFromLeft(r.getWidth() * 0.5f - 7);
  r.removeFromLeft(14);
  // report
  g.setColour(p.face); g.fillRoundedRectangle(left, 6);
  g.setColour(p.line); g.drawRoundedRectangle(left.reduced(0.5f), 6, 1);
  auto text = left.reduced(12, 10);
  juce::StringArray lines;
  lines.addLines(report_);
  const juce::Font f = mono(9.5f);
  for (const auto& l : lines) {
    if (l.startsWith("modules")) break;
    if (text.getHeight() < 15) break;
    auto row = text.removeFromTop(15);
    drawText(g, l.substring(0, 12), row.removeFromLeft(92), juce::Justification::centredLeft, p.ink2, f);
    drawText(g, l.substring(12), row, juce::Justification::centredLeft, p.ink, f);
  }
  // per-module cost
  text.removeFromTop(8);
  drawLabel(g, "cost per block, microseconds", text.removeFromTop(14), juce::Justification::centredLeft, p.ink2, 8.5f);
  auto& perf = proc_.engine.perf();
  float most = 1;
  for (int s = 0; s < proc_.engine.numSlots(); s++) most = juce::jmax(most, perf.moduleUs[s].load());
  for (int s = 0; s < proc_.engine.numSlots() && text.getHeight() >= 14; s++) {
    const auto& sl = proc_.engine.slot(s);
    const bool on = sl.on < 0 || proc_.value(sl.on) > 0.5f;
    auto row = text.removeFromTop(14);
    drawLabel(g, S(sl.info->tag), row.removeFromLeft(64), juce::Justification::centredLeft, on ? p.ink : p.ink2, 8.5f);
    const float us = on ? perf.moduleUs[s].load() : 0.0f;
    drawText(g, on ? juce::String(us, 1) : juce::String("off"), row.removeFromRight(48), juce::Justification::centredRight, on ? p.ink : p.ink2, mono(9));
    auto bar = row.withSizeKeepingCentre(row.getWidth() - 8, 4);
    g.setColour(p.track); g.fillRoundedRectangle(bar, 2);
    g.setColour(p.accent); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * us / most), 2);
  }
  // log
  g.setColour(p.lcd); g.fillRoundedRectangle(r, 6);
  auto lr = r.reduced(12, 10);
  drawLabel(g, "session log", lr.removeFromTop(14), juce::Justification::centredLeft, p.lcdInk2, 8.5f);
  const int fit = int(lr.getHeight() / 13.0f);
  const int from = juce::jmax(0, int(log_.size()) - fit);
  const juce::Font lf = mono(8.5f);
  for (int i = from; i < int(log_.size()); i++) {
    const juce::String line = S(log_[size_t(i)]);
    const bool bad = line.contains("\"lvl\":\"warn\"") || line.contains("\"lvl\":\"error\"");
    drawText(g, line, lr.removeFromTop(13), juce::Justification::centredLeft, bad ? p.accent : p.lcdInk.withAlpha(0.85f), lf);
  }
}

}  // namespace gxapp
