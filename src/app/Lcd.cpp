#include "Lcd.h"
#include <cmath>

namespace gxapp {

namespace {
constexpr int kScope = 2048;
}

Lcd::Lcd(Processor& p) : proc_(p), in_(kScope), out_(kScope), tune_(4096) {
  for (int s = 0; s < p.engine.numSlots(); s++) chain_.push_back(s);
  chainBox_.resize(chain_.size());
  chainOn_.assign(chain_.size(), 0);
  setMouseCursor(juce::MouseCursor::NormalCursor);
}

void Lcd::resized() {
  auto r = getLocalBounds().reduced(16, 12);
  chainArea_ = r.removeFromBottom(22);
  r.removeFromBottom(8);
  readArea_ = r.removeFromRight(214);
  r.removeFromRight(14);
  patchArea_ = r.removeFromLeft(juce::jmin(410, r.getWidth() / 2));
  r.removeFromLeft(14);
  scopeArea_ = r;
  const int n = int(chain_.size());
  const float w = float(chainArea_.getWidth()) / float(n);
  for (int i = 0; i < n; i++)
    chainBox_[size_t(i)] = juce::Rectangle<float>(float(chainArea_.getX()) + w * float(i), float(chainArea_.getY()), w - 4, float(chainArea_.getHeight())).toNearestInt();
}

void Lcd::refresh() {
  tick_++;
  proc_.engine.inScope().read(in_.data(), kScope);
  proc_.engine.outScope().read(out_.data(), kScope);
  if (proc_.tuner()) {
    proc_.engine.inScope().read(tune_.data(), int(tune_.size()));
    const gx::Pitch p = tuner_.detect(tune_.data(), int(tune_.size()), proc_.engine.sampleRate(), 440.0f);
    if (p.valid) { cents_ = pitch_.valid && p.note == pitch_.note ? cents_ + (p.cents - cents_) * 0.35f : p.cents; pitch_ = p; silentFor_ = 0; }
    else if (++silentFor_ > 20) pitch_.valid = false;
  }
  if (tick_ % 6 == 0) {
    auto& perf = proc_.engine.perf();
    const double sr = proc_.engine.sampleRate() > 0 ? proc_.engine.sampleRate() : 48000.0;
    double lat = double(proc_.engine.latencySamples());
    if (proc_.host) { const DeviceInfo d = proc_.host->device(); lat += d.open ? double(d.inLatency + d.outLatency) : 0.0; }
    const auto probe = proc_.engine.probe().result();
    lat_ = juce::String(probe.valid ? probe.ms : 1000.0 * lat / sr, 1);
    const float load = perf.load.load();
    cpu_ = load < 0.1f ? juce::String(100.0f * load, 1) : juce::String(juce::roundToInt(100.0f * load));
    cpuHot_ = perf.peakLoad.load() > 0.8f;
    bpm_ = juce::String(juce::roundToInt(proc_.value("tempo.bpm")));
    lvl_ = juce::String(proc_.value("out.trim"), 1);
  }
  for (size_t i = 0; i < chain_.size(); i++) {
    const auto& s = proc_.engine.slot(chain_[i]);
    chainOn_[i] = char(s.on < 0 || proc_.value(s.on) > 0.5f);
  }
  repaint();
}

void Lcd::paint(juce::Graphics& g) {
  const auto& p = pal();
  auto r = getLocalBounds().toFloat();
  g.setColour(p.lcd);
  g.fillRoundedRectangle(r, 9);
  g.setColour(juce::Colours::white.withAlpha(0.05f));
  g.drawRoundedRectangle(r.reduced(0.5f), 9, 1);
  if (proc_.tuner()) paintTuner(g, patchArea_.getUnion(scopeArea_).toFloat());
  else { paintPatch(g, patchArea_.toFloat()); paintScope(g, scopeArea_.toFloat()); }
  paintReadouts(g, readArea_.toFloat());
  paintChain(g, chainArea_.toFloat());
}

void Lcd::paintPatch(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const int i = proc_.patch();
  const bool have = i >= 0 && i < proc_.bank.size();
  auto top = r.removeFromTop(14);
  drawLabel(g, have ? S(proc_.bank.at(i).bank) : juce::String("NO PATCH"), top, juce::Justification::centredLeft, p.lcdInk2, 9.0f, 0.16f);
  if (proc_.dirty()) drawLabel(g, "EDITED", top, juce::Justification::centredRight, p.accent, 8.5f, 0.14f);
  auto name = r.removeFromTop(40);
  auto scene = name.removeFromRight(30).withSizeKeepingCentre(26, 24);
  g.setColour(proc_.sceneB() ? p.accent : p.lcd3);
  g.fillRoundedRectangle(scene, 4);
  drawText(g, proc_.sceneB() ? "B" : "A", scene, juce::Justification::centred, proc_.sceneB() ? juce::Colours::white : p.lcdInk, mono(13, true));
  juce::Font big = sans(27, true);
  const juce::String text = proc_.patchName();
  const float w = juce::GlyphArrangement::getStringWidth(big, text);
  if (w > name.getWidth() - 8) big = sans(27.0f * juce::jmax(0.55f, (name.getWidth() - 8) / w), true);
  drawText(g, text, name, juce::Justification::centredLeft, p.lcdInk, big);
  if (have) {
    g.setColour(p.lcdInk2.brighter(0.25f));
    g.setFont(mono(9.5f));
    g.drawFittedText(S(proc_.bank.at(i).note), r.withTrimmedTop(2).toNearestInt(), juce::Justification::topLeft, 3, 1.0f);
  }
}

void Lcd::paintScope(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  g.setColour(p.lcd2);
  g.fillRoundedRectangle(r, 5);
  g.setColour(p.lcd3.withAlpha(0.6f));
  g.fillRect(r.getX() + 6, r.getCentreY(), r.getWidth() - 12, 1.0f);
  drawLabel(g, "IN", { r.getX() + 8, r.getY() + 5, 30, 10 }, juce::Justification::centredLeft, p.lcdInk2, 8.0f);
  drawLabel(g, "OUT", { r.getRight() - 38, r.getY() + 5, 30, 10 }, juce::Justification::centredRight, p.accent, 8.0f);
  // start the trace on a rising zero crossing so it stands still while a note rings
  const int span = 1024;
  int start = kScope - span - 1;
  for (int i = kScope - span - 1; i > 64; i--)
    if (out_[size_t(i - 1)] <= 0 && out_[size_t(i)] > 0) { start = i; break; }
  const auto trace = [&](const std::vector<float>& buf, juce::Colour c, float thick, float gain) {
    juce::Path path;
    const int cols = juce::jmax(8, int(r.getWidth()) - 12);
    for (int x = 0; x < cols; x++) {
      const int a = start + x * span / cols, b = juce::jmax(a + 1, start + (x + 1) * span / cols);
      float lo = 1, hi = -1;
      for (int k = a; k < b && k < kScope; k++) { lo = juce::jmin(lo, buf[size_t(k)]); hi = juce::jmax(hi, buf[size_t(k)]); }
      const float v = std::abs(hi) > std::abs(lo) ? hi : lo;
      const float y = r.getCentreY() - juce::jlimit(-1.0f, 1.0f, v * gain) * (r.getHeight() * 0.5f - 5);
      if (x == 0) path.startNewSubPath(r.getX() + 6, y); else path.lineTo(r.getX() + 6 + float(x), y);
    }
    g.setColour(c);
    g.strokePath(path, juce::PathStrokeType(thick, juce::PathStrokeType::curved));
  };
  // auto-ranging: quiet playing still fills the window
  float peak = 0;
  for (int i = start; i < start + span && i < kScope; i++) peak = juce::jmax(peak, std::abs(out_[size_t(i)]), std::abs(in_[size_t(i)]));
  range_ = peak > range_ ? peak : range_ + (peak - range_) * 0.08f;
  const float gain = 0.9f / juce::jmax(0.02f, range_);
  trace(in_, p.lcdInk2.withAlpha(0.9f), 1.0f, gain);
  trace(out_, p.accent, 1.5f, gain);
  if (proc_.engine.muted()) drawLabel(g, "MUTED", r.withTrimmedBottom(6), juce::Justification::centredBottom, p.lcdInk, 9.0f, 0.2f, true);
}

void Lcd::paintTuner(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  g.setColour(p.lcd2);
  g.fillRoundedRectangle(r, 5);
  auto left = r.removeFromLeft(170).reduced(14, 8);
  const bool ok = pitch_.valid;
  const bool inTune = ok && std::abs(cents_) < 3.0f;
  drawLabel(g, "TUNER", left.removeFromTop(12), juce::Justification::centredLeft, p.lcdInk2, 9.0f, 0.16f);
  const juce::String name = ok ? S(pitch_.name) : juce::String::fromUTF8("\xe2\x80\x93");
  drawText(g, name.dropLastCharacters(ok ? 1 : 0), left.removeFromTop(52), juce::Justification::centredLeft, inTune ? p.good : p.lcdInk, sans(46, true));
  drawLabel(g, ok ? juce::String(pitch_.hz, 1) + " Hz   octave " + name.getLastCharacters(1) : juce::String("play a string"), left, juce::Justification::topLeft, p.lcdInk2, 9.0f, 0.08f);

  auto scale = r.reduced(18, 0).withTrimmedTop(18).withTrimmedBottom(16);
  const float cx = scale.getCentreX(), half = scale.getWidth() * 0.5f;
  for (int c = -50; c <= 50; c += 5) {
    const float x = cx + half * float(c) / 50.0f;
    const bool major = c % 25 == 0;
    g.setColour(c == 0 ? p.lcdInk : p.lcd3.brighter(major ? 0.5f : 0.0f));
    g.fillRect(x - 0.5f, scale.getCentreY() - (c == 0 ? 26.0f : major ? 14.0f : 8.0f), c == 0 ? 2.0f : 1.0f, c == 0 ? 52.0f : major ? 28.0f : 16.0f);
  }
  drawLabel(g, "FLAT", { scale.getX(), scale.getBottom() - 2, 60, 12 }, juce::Justification::centredLeft, p.lcdInk2, 8.0f);
  drawLabel(g, "SHARP", { scale.getRight() - 60, scale.getBottom() - 2, 60, 12 }, juce::Justification::centredRight, p.lcdInk2, 8.0f);
  if (ok) {
    const float x = cx + half * juce::jlimit(-50.0f, 50.0f, cents_) / 50.0f;
    g.setColour(inTune ? p.good : p.accent);
    g.fillRoundedRectangle(x - 3, scale.getCentreY() - 30, 6, 60, 3);
    drawText(g, (cents_ >= 0 ? "+" : "") + juce::String(juce::roundToInt(cents_)) + " cents", { cx - 60, scale.getY() - 16, 120, 12 }, juce::Justification::centred, inTune ? p.good : p.lcdInk, mono(10));
  }
  if (proc_.engine.muted()) drawLabel(g, "OUTPUT MUTED", { scale.getRight() - 120, scale.getY() - 16, 120, 12 }, juce::Justification::centredRight, p.lcdInk2, 8.0f);
}

void Lcd::paintReadouts(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const float w = r.getWidth() / 2, h = r.getHeight() / 2;
  const auto cell = [&](int col, int row, const char* label, const juce::String& value, const char* unit, bool hot) {
    auto c = juce::Rectangle<float>(r.getX() + w * float(col), r.getY() + h * float(row), w - 6, h - 6);
    g.setColour(p.lcd2);
    g.fillRoundedRectangle(c, 5);
    c = c.reduced(9, 6);
    drawLabel(g, label, c.removeFromTop(11), juce::Justification::centredLeft, p.lcdInk2, 8.0f, 0.14f);
    const juce::Font f = mono(17, true);
    drawText(g, value, c, juce::Justification::bottomLeft, hot ? p.accent : p.lcdInk, f);
    drawLabel(g, unit, c.withTrimmedLeft(juce::GlyphArrangement::getStringWidth(f, value) + 5).withTrimmedBottom(2), juce::Justification::bottomLeft, p.lcdInk2, 8.5f, 0.06f);
  };
  cell(0, 0, "Latency", lat_, "ms", false);
  cell(1, 0, "CPU", cpu_, "%", cpuHot_);
  cell(0, 1, "Tempo", bpm_, "bpm", false);
  cell(1, 1, "Patch level", lvl_, "dB", false);
}

void Lcd::paintChain(juce::Graphics& g, juce::Rectangle<float>) {
  const auto& p = pal();
  for (size_t i = 0; i < chain_.size(); i++) {
    const auto& s = proc_.engine.slot(chain_[i]);
    auto b = chainBox_[i].toFloat();
    const bool on = chainOn_[i] != 0, sw = s.on >= 0, hover = hover_ == int(i) && sw;
    g.setColour(on && sw ? p.accent.withAlpha(hover ? 1.0f : 0.92f) : hover ? p.lcd3 : p.lcd2);
    g.fillRoundedRectangle(b, 4);
    if (!sw) { g.setColour(p.lcd3); g.drawRoundedRectangle(b.reduced(0.5f), 4, 1); }
    drawLabel(g, S(s.info->tag), b, juce::Justification::centred, on && sw ? juce::Colours::white : sw ? p.lcdInk2 : p.lcdInk, 8.5f, 0.1f, on);
  }
}

int Lcd::chainAt(juce::Point<int> pt) const {
  for (size_t i = 0; i < chainBox_.size(); i++)
    if (chainBox_[i].expanded(2, 3).contains(pt)) return int(i);
  return -1;
}

void Lcd::mouseMove(const juce::MouseEvent& e) {
  const int h = chainAt(e.getPosition());
  if (h != hover_) { hover_ = h; repaint(chainArea_); }
  const bool click = (h >= 0 && proc_.engine.slot(chain_[size_t(h)]).on >= 0) || (!proc_.tuner() && patchArea_.contains(e.getPosition()));
  setMouseCursor(click ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void Lcd::mouseExit(const juce::MouseEvent&) { hover_ = -1; repaint(chainArea_); }

void Lcd::mouseDown(const juce::MouseEvent& e) {
  const int h = chainAt(e.getPosition());
  if (h >= 0) {
    const auto& s = proc_.engine.slot(chain_[size_t(h)]);
    if (s.on >= 0) proc_.setValue(s.on, proc_.value(s.on) > 0.5f ? 0.0f : 1.0f);
  } else if (!proc_.tuner() && patchArea_.contains(e.getPosition()) && onPatchClick) onPatchClick();
}

}  // namespace gxapp
