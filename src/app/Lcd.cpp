#include "Lcd.h"
#include <cmath>

namespace gxapp {

namespace {
constexpr int kScope = 2048, kStations = 14;    // more patches than that in a bank: the dial shows those around the current one
}

Lcd::Lcd(Processor& p) : proc_(p), in_(kScope), out_(kScope), tune_(4096) {
  for (int s = 0; s < p.engine.numSlots(); s++) chain_.push_back(s);
  chainBox_.resize(chain_.size());
  chainOn_.assign(chain_.size(), 0);
  setMouseCursor(juce::MouseCursor::NormalCursor);
}

void Lcd::resized() {
  auto r = getLocalBounds().withTrimmedLeft(18).withTrimmedRight(18).withTrimmedTop(12).withTrimmedBottom(7);
  chainArea_ = r.removeFromBottom(23);
  r.removeFromBottom(8);
  dialArea_ = r.removeFromBottom(30);
  r.removeFromBottom(4);
  readArea_ = r.removeFromRight(200);
  r.removeFromRight(20);
  patchArea_ = r.removeFromLeft(juce::jmin(410, r.getWidth() / 2));
  r.removeFromLeft(20);
  scopeArea_ = r;
  tuneArea_ = patchArea_.getUnion(scopeArea_).withBottom(dialArea_.getBottom() + 2);
  const int n = int(chain_.size());
  const float w = float(chainArea_.getWidth()) / float(n);
  for (int i = 0; i < n; i++)
    chainBox_[size_t(i)] = juce::Rectangle<float>(float(chainArea_.getX()) + w * float(i), float(chainArea_.getY()), w, float(chainArea_.getHeight())).toNearestInt();
  glass_ = {};
  sync();
}

void Lcd::sync() {
  stations_.clear();
  firstStation_ = 0;
  const int cur = proc_.patch();
  if (cur >= 0 && cur < proc_.bank.size()) {
    int here = 0;
    for (int i = 0; i < proc_.bank.size(); i++)
      if (proc_.bank.at(i).bank == proc_.bank.at(cur).bank) { if (i == cur) here = int(stations_.size()); stations_.push_back(i); }
    if (const int n = int(stations_.size()); n > kStations) {
      firstStation_ = juce::jlimit(0, n - kStations, here - kStations / 2);
      stations_ = std::vector<int>(stations_.begin() + firstStation_, stations_.begin() + firstStation_ + kStations);
    }
  }
  repaint();
}

float Lcd::stationX(int k) const { return float(dialArea_.getX()) + float(dialArea_.getWidth()) * (float(k) + 0.5f) / float(juce::jmax(1, int(stations_.size()))); }

void Lcd::refresh() {
  tick_++;
  proc_.engine.inScope().read(in_.data(), kScope);
  proc_.engine.outScope().read(out_.data(), kScope);
  const bool tuner = proc_.tuner();
  if (tuner != wasTuner_) { wasTuner_ = tuner; repaint(); }
  if (tuner) {
    proc_.engine.inScope().read(tune_.data(), int(tune_.size()));
    const gx::Pitch p = tuner_.detect(tune_.data(), int(tune_.size()), proc_.engine.sampleRate(), 440.0f);
    const bool was = pitch_.valid;
    if (p.valid) { cents_ = pitch_.valid && p.note == pitch_.note ? cents_ + (p.cents - cents_) * 0.35f : p.cents; pitch_ = p; silentFor_ = 0; }
    else if (++silentFor_ > 20) pitch_.valid = false;
    if (p.valid || was != pitch_.valid || proc_.engine.muted() != wasMuted_) repaint(tuneArea_);
  } else {
    // a silent guitar leaves the trace alone
    float peak = 0;
    for (int i = 0; i < kScope; i++) peak = juce::jmax(peak, std::abs(in_[size_t(i)]), std::abs(out_[size_t(i)]));
    const bool flat = peak < 1e-4f;
    if (!flat || !flat_ || proc_.engine.muted() != wasMuted_) repaint(scopeArea_);
    flat_ = flat;
  }
  wasMuted_ = proc_.engine.muted();
  if (tick_ % 6 == 0) {
    auto& perf = proc_.engine.perf();
    const double sr = proc_.engine.sampleRate() > 0 ? proc_.engine.sampleRate() : 48000.0;
    double lat = double(proc_.engine.latencySamples());
    if (proc_.host) { const DeviceInfo d = proc_.host->device(); lat += d.open ? double(d.inLatency + d.outLatency) : 0.0; }
    const auto probe = proc_.engine.probe().result();
    const float load = perf.load.load();
    const auto set = [this](juce::String& s, const juce::String& v) { if (s != v) { s = v; repaint(readArea_); } };
    set(lat_, juce::String(probe.valid ? probe.ms : 1000.0 * lat / sr, 1));
    set(cpu_, load < 0.1f ? juce::String(100.0f * load, 1) : juce::String(juce::roundToInt(100.0f * load)));
    set(bpm_, juce::String(juce::roundToInt(proc_.value("tempo.bpm"))));
    set(lvl_, number(proc_.value("out.trim"), 1));
    if (const bool hot = perf.peakLoad.load() > 0.8f; hot != cpuHot_) { cpuHot_ = hot; repaint(readArea_); }
  }
  for (size_t i = 0; i < chain_.size(); i++) {
    const auto& s = proc_.engine.slot(chain_[i]);
    const char on = char(s.on < 0 || proc_.value(s.on) > 0.5f);
    if (on != chainOn_[i]) { chainOn_[i] = on; repaint(chainBox_[i]); }
  }
  // the needle
  for (int k = 0; k < int(stations_.size()); k++) {
    if (stations_[size_t(k)] != proc_.patch()) continue;
    const float to = stationX(k);
    if (needle_ < 0) needle_ = to;
    if (std::abs(to - needle_) < 0.05f) break;
    const float was = needle_;
    needle_ = std::abs(to - needle_) < 0.6f ? to : needle_ + (to - needle_) * 0.38f;
    for (float x : { was, needle_ }) repaint(int(x) - 4, dialArea_.getY() - 4, 9, dialArea_.getHeight() + 8);
  }
}

void Lcd::paint(juce::Graphics& g) {
  paintGlass(g);
  if (proc_.tuner()) { if (touches(g, tuneArea_.toFloat())) paintTuner(g, tuneArea_.toFloat()); }
  else {
    if (touches(g, dialArea_.toFloat().expanded(0, 4))) paintDial(g, dialArea_.toFloat());
    if (touches(g, patchArea_.toFloat())) paintPatch(g, patchArea_.toFloat());
    if (touches(g, scopeArea_.toFloat())) paintScope(g, scopeArea_.toFloat());
  }
  if (touches(g, readArea_.toFloat())) paintReadouts(g, readArea_.toFloat());
  if (touches(g, chainArea_.toFloat())) paintChain(g);
}

// Black glass, and the glow of a lamp that sits behind the dial. Dithered: a gradient this dark
// would show steps.
void Lcd::paintGlass(juce::Graphics& g) {
  const auto& p = pal();
  const auto r = getLocalBounds().toFloat();
  const float s = juce::jlimit(0.5f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
  if (glass_.isNull() || std::abs(s - glassScale_) > 0.001f) {
    glassScale_ = s;
    const int w = juce::jmax(1, int(std::ceil(r.getWidth() * s))), h = juce::jmax(1, int(std::ceil(r.getHeight() * s)));
    glass_ = juce::Image(juce::Image::RGB, w, h, false);
    juce::Image::BitmapData px(glass_, juce::Image::BitmapData::writeOnly);
    juce::Random rnd(3);
    const float dial = float(dialArea_.getBottom() - 6) * s;
    std::vector<float> across(static_cast<size_t>(w));
    for (int x = 0; x < w; x++) { const float d = (float(x) / float(w) - 0.5f) / 0.40f; across[size_t(x)] = 0.30f + 0.70f * std::exp(-d * d); }
    for (int y = 0; y < h; y++) {
      const float d = (float(y) - dial) / float(h), glow = 0.72f * std::exp(-d * d * 42.0f) + 0.28f * std::exp(-d * d * 5.0f);
      const float shade = juce::jmin(1.0f, 0.35f + float(y) / (8.0f * s));                                // the bezel's shadow
      for (int x = 0; x < w; x++) {
        const float k = glow * across[size_t(x)], n = rnd.nextFloat();
        const auto c = [&](juce::uint8 base, float add) { return juce::uint8(juce::jlimit(0.0f, 255.0f, (float(base) + add * k) * shade + n)); };
        px.setPixelColour(x, y, juce::Colour(c(p.lcd.getRed(), 74), c(p.lcd.getGreen(), 42), c(p.lcd.getBlue(), 11)));
      }
    }
  }
  g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
  g.setFillType(juce::FillType(glass_, juce::AffineTransform::scale(r.getWidth() * s / float(glass_.getWidth()) / s, r.getHeight() * s / float(glass_.getHeight()) / s)));
  if (r.reduced(6).contains(g.getClipBounds().toFloat())) g.fillRect(g.getClipBounds());
  else {
    g.fillRoundedRectangle(r, kPlateR);
    g.setGradientFill(juce::ColourGradient(juce::Colours::black, 0, 0, p.hi.withMultipliedAlpha(1.3f), 0, r.getBottom(), false));
    g.drawRoundedRectangle(r.reduced(0.5f), kPlateR, 1);
  }
  g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
}

void Lcd::paintPatch(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const int i = proc_.patch();
  const bool have = i >= 0 && i < proc_.bank.size();
  auto top = r.removeFromTop(13);
  drawLabel(g, have ? S(proc_.bank.at(i).bank) : juce::String("NO PATCH"), top, juce::Justification::centredLeft, p.lcdInk2, 9.5f, 0.14f);
  if (proc_.dirty()) drawLabel(g, "EDITED", top, juce::Justification::centredRight, p.lamp, 9.0f, 0.12f);
  auto name = r.removeFromTop(38);
  const auto scene = name.removeFromRight(26).withSizeKeepingCentre(26, 24);
  g.setColour(p.lamp);
  if (proc_.sceneB()) g.fillRoundedRectangle(scene, kKeyR);
  else g.drawRoundedRectangle(scene.reduced(0.5f), kKeyR, 1);
  drawText(g, proc_.sceneB() ? "B" : "A", scene, juce::Justification::centred, proc_.sceneB() ? p.lcd : p.lamp, mono(14, true));
  juce::Font big = sans(30, true);
  const juce::String text = proc_.patchName();
  const float w = juce::GlyphArrangement::getStringWidth(big, text), room = name.getWidth() - 10;
  if (w > room) big = sans(30.0f * juce::jmax(0.55f, room / w), true);
  drawText(g, text, name.withTrimmedRight(4), juce::Justification::centredLeft, p.lcdInk, big);
  if (have) {
    g.setColour(p.lcdInk2);
    g.setFont(mono(10.5f));
    g.drawFittedText(S(proc_.bank.at(i).note), r.withTrimmedTop(1).withTrimmedRight(40).toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
  }
}

void Lcd::paintScope(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  g.setColour(p.lcd3.withAlpha(0.5f));
  g.fillRect(r.getX(), r.getCentreY() - 0.5f, r.getWidth(), 1.0f);
  // start the trace on a rising zero crossing so it stands still while a note rings
  const int span = 1024;
  int start = kScope - span - 1;
  for (int i = kScope - span - 1; i > 64; i--)
    if (out_[size_t(i - 1)] <= 0 && out_[size_t(i)] > 0) { start = i; break; }
  const auto trace = [&](const std::vector<float>& buf, juce::Colour c, float thick, float gain) {
    juce::Path path;
    const int cols = juce::jmax(8, int(r.getWidth()));
    path.preallocateSpace(cols * 3);
    for (int x = 0; x < cols; x++) {
      const int a = start + x * span / cols, b = juce::jmax(a + 1, start + (x + 1) * span / cols);
      float lo = 1, hi = -1;
      for (int k = a; k < b && k < kScope; k++) { lo = juce::jmin(lo, buf[size_t(k)]); hi = juce::jmax(hi, buf[size_t(k)]); }
      const float v = std::abs(hi) > std::abs(lo) ? hi : lo;
      const float y = r.getCentreY() - juce::jlimit(-1.0f, 1.0f, v * gain) * (r.getHeight() * 0.5f - 2);
      if (x == 0) path.startNewSubPath(r.getX(), y); else path.lineTo(r.getX() + float(x), y);
    }
    g.setColour(c);
    g.strokePath(path, juce::PathStrokeType(thick, juce::PathStrokeType::beveled));
  };
  // auto-ranging: quiet playing still fills the window
  float peak = 0;
  for (int i = start; i < start + span && i < kScope; i++) peak = juce::jmax(peak, std::abs(out_[size_t(i)]), std::abs(in_[size_t(i)]));
  range_ = peak > range_ ? peak : range_ + (peak - range_) * 0.08f;
  const float gain = 0.9f / juce::jmax(0.02f, range_);
  trace(in_, p.lcdInk2.withAlpha(0.75f), 1.0f, gain);
  trace(out_, p.lamp.withMultipliedAlpha(flat_ ? 0.4f : 1.0f), 1.5f, gain);
  drawLabel(g, "IN", r.withHeight(12), juce::Justification::centredLeft, p.lcdInk2, 9.0f);
  drawLabel(g, "OUT", r.withHeight(12), juce::Justification::centredRight, p.lamp, 9.0f);
  if (proc_.engine.muted()) drawLabel(g, "MUTED", r, juce::Justification::centredBottom, p.lcdAlert, 10.0f, 0.2f, true);
}

void Lcd::paintTuner(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  auto left = r.removeFromLeft(170);
  const bool ok = pitch_.valid;
  const bool inTune = ok && std::abs(cents_) < 3.0f;
  drawLabel(g, "TUNER", left.removeFromTop(13), juce::Justification::centredLeft, p.lcdInk2, 9.5f, 0.14f);
  const juce::String name = ok ? S(pitch_.name) : juce::String::fromUTF8("\xe2\x80\x93");
  drawText(g, name.dropLastCharacters(ok ? 1 : 0), left.removeFromTop(76), juce::Justification::centredLeft, inTune ? p.good : p.lcdInk, sans(70, true));
  drawText(g, ok ? juce::String(pitch_.hz, 1) + " Hz    octave " + name.getLastCharacters(1) : juce::String("Play a string"), left.removeFromTop(16), juce::Justification::centredLeft, p.lcdInk2, mono(11));

  // the patch dial makes way for this one: the needle stands in the middle when the string is right
  drawText(g, !ok ? juce::String() : inTune ? juce::String("in tune") : (cents_ >= 0 ? "+" : "") + number(cents_, 0) + " cents", r.withHeight(16), juce::Justification::centred, inTune ? p.good : p.lcdInk, mono(13, inTune));
  if (proc_.engine.muted()) drawLabel(g, "OUTPUT MUTED", r.withHeight(13), juce::Justification::centredRight, p.lcdInk2, 9.0f);
  auto scale = r.withTrimmedTop(24).withTrimmedBottom(18).withTrimmedLeft(8).withTrimmedRight(8);
  const float cx = scale.getCentreX(), half = scale.getWidth() * 0.5f, base = scale.getBottom();
  if (inTune) { g.setColour(p.good.withAlpha(0.20f)); g.fillRect(cx - half * 0.06f, scale.getY(), half * 0.12f, scale.getHeight()); }
  g.setColour(p.lcdInk2.withAlpha(0.5f));
  g.fillRect(scale.getX(), base, scale.getWidth(), 1.0f);
  for (int c = -50; c <= 50; c += 2) {
    const bool ten = c % 10 == 0;
    const float x = cx + half * float(c) / 50.0f, h = c == 0 ? scale.getHeight() : ten ? 16.0f : 7.0f;
    g.setColour(c == 0 ? p.lcdInk : ten ? p.lcdInk2 : p.lcdInk2.withAlpha(0.5f));
    g.fillRect(x - (c == 0 ? 1.0f : 0.5f), base - h, c == 0 ? 2.0f : 1.0f, h);
    if (ten && c % 20 == 0 && c != 0) drawText(g, (c > 0 ? "+" : juce::String::fromUTF8("\xe2\x88\x92")) + juce::String(std::abs(c)), { x - 20, base + 3, 40, 14 }, juce::Justification::centred, p.lcdInk2, mono(10.5f));
  }
  drawLabel(g, "FLAT", { scale.getX(), base + 3, 60, 14 }, juce::Justification::centredLeft, p.lcdInk2, 9.0f);
  drawLabel(g, "SHARP", { scale.getRight() - 60, base + 3, 60, 14 }, juce::Justification::centredRight, p.lcdInk2, 9.0f);
  if (ok) {
    g.setColour(inTune ? p.good : p.lamp);
    g.fillRoundedRectangle(cx + half * juce::jlimit(-50.0f, 50.0f, cents_) / 50.0f - 2, scale.getY() + 4, 4, scale.getHeight() + 1, 1);
  }
}

void Lcd::paintReadouts(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const float w = r.getWidth() / 2, h = r.getHeight() / 2;
  const auto cell = [&](int col, int row, const char* label, const juce::String& value, const char* unit, bool hot) {
    auto c = juce::Rectangle<float>(r.getX() + w * float(col), r.getY() + h * float(row), w, h);
    drawLabel(g, label, c.removeFromTop(12), juce::Justification::centredLeft, p.lcdInk2, 9.0f, 0.12f);
    const juce::Font f = mono(19, true);
    c = c.removeFromTop(24);
    drawText(g, value, c, juce::Justification::centredLeft, hot ? p.lcdAlert : p.lcdInk, f);
    drawText(g, unit, c.withTrimmedLeft(juce::GlyphArrangement::getStringWidth(f, value) + 4).withTrimmedTop(5), juce::Justification::centredLeft, p.lcdInk2, mono(11));
  };
  cell(0, 0, "Latency", lat_, "ms", false);
  cell(1, 0, "CPU", cpu_, "%", cpuHot_);
  cell(0, 1, "Tempo", bpm_, "bpm", false);
  cell(1, 1, "Patch level", lvl_, "dB", false);
}

void Lcd::paintDial(juce::Graphics& g, juce::Rectangle<float> r) {
  const auto& p = pal();
  const float base = r.getBottom();
  const int n = int(stations_.size());
  // the scale: tens of marks from one station to the next, about 12 pixels apart
  if (n > 0) {
    const float cell = r.getWidth() / float(n);
    const int steps = 10 * juce::jmax(1, juce::roundToInt(cell / 120.0f)), total = steps * n;
    g.setColour(p.lcdInk2.withAlpha(0.5f));
    for (int k = 0; k <= total; k++) {
      if (k % steps == steps / 2) continue;                          // a station stands there
      const float h = k % 5 == 0 ? 6.0f : 3.5f;
      g.fillRect(r.getX() + r.getWidth() * float(k) / float(total) - 0.5f, base - h, 1.0f, h);
    }
  }
  g.setColour(p.lcdInk2.withAlpha(0.55f));
  g.fillRect(r.getX(), base, r.getWidth(), 1.0f);
  const float cell = r.getWidth() / float(juce::jmax(1, n));
  for (int k = 0; k < n; k++) {
    if (stations_[size_t(k)] >= proc_.bank.size()) break;              // a patch was deleted; sync() is on its way
    const bool sel = stations_[size_t(k)] == proc_.patch(), over = hoverStation_ == k;
    const float x = stationX(k);
    g.setColour(p.lcdInk2);
    g.fillRect(juce::Rectangle<float>(1.2f, 10).withCentre({ x, base - 5 }));
    drawText(g, S(proc_.bank.at(stations_[size_t(k)]).name), { x - cell * 0.5f + 3, r.getY(), cell - 6, 14 }, juce::Justification::centred, sel ? p.lamp : over ? p.lcdInk : p.lcdInk2, mono(10.5f, sel));
  }
  if (needle_ >= 0 && n > 0) { g.setColour(p.lamp); g.fillRoundedRectangle(juce::Rectangle<float>(needle_ - 1.25f, r.getY() + 15, 2.5f, base - r.getY() - 11), 1); }
}

void Lcd::paintChain(juce::Graphics& g) {
  const auto& p = pal();
  for (size_t i = 0; i < chain_.size(); i++) {
    const auto b = chainBox_[i].toFloat();
    if (!touches(g, b)) continue;
    const auto& s = proc_.engine.slot(chain_[i]);
    const bool on = chainOn_[i] != 0, sw = s.on >= 0, hover = hover_ == int(i) && (sw || s.info->wide == 0);
    // a bright tag over a lit bar: on. No bar at all: cannot be switched off
    drawLabel(g, S(s.info->tag), b.withTrimmedBottom(7), juce::Justification::centred, hover ? p.lcdInk : on ? (sw ? p.lamp : p.lcdInk2) : p.lcdInk2.withAlpha(0.70f), 10.5f, 0.12f, on && sw);
    if (!sw) continue;
    g.setColour(on ? p.lamp : p.lcd3.withAlpha(0.6f));
    g.fillRoundedRectangle(juce::Rectangle<float>(b.getWidth() - 14, 3).withCentre({ b.getCentreX(), b.getBottom() - 3 }), 1);
  }
}

int Lcd::chainAt(juce::Point<int> pt) const {
  for (size_t i = 0; i < chainBox_.size(); i++)
    if (chainBox_[i].expanded(0, 3).contains(pt)) return int(i);
  return -1;
}

int Lcd::stationAt(juce::Point<int> pt) const {
  if (stations_.empty() || proc_.tuner() || !dialArea_.contains(pt)) return -1;
  return juce::jlimit(0, int(stations_.size()) - 1, int(float(pt.x - dialArea_.getX()) * float(stations_.size()) / float(dialArea_.getWidth())));
}

bool Lcd::clickable(juce::Point<int> pt) const {
  const int h = chainAt(pt);
  return h >= 0 ? proc_.engine.slot(chain_[size_t(h)]).on >= 0 || proc_.engine.slot(chain_[size_t(h)]).info->wide == 0 : stationAt(pt) >= 0 || (!proc_.tuner() && patchArea_.contains(pt));
}

void Lcd::mouseMove(const juce::MouseEvent& e) {
  const int h = chainAt(e.getPosition()), s = stationAt(e.getPosition());
  if (h != hover_) { hover_ = h; repaint(chainArea_); }
  if (s != hoverStation_) { hoverStation_ = s; repaint(dialArea_); }
  setMouseCursor(clickable(e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void Lcd::mouseExit(const juce::MouseEvent&) { hover_ = hoverStation_ = -1; repaint(chainArea_.getUnion(dialArea_)); }

void Lcd::mouseDown(const juce::MouseEvent& e) {
  const int h = chainAt(e.getPosition()), st = stationAt(e.getPosition());
  if (h >= 0) {
    const auto& s = proc_.engine.slot(chain_[size_t(h)]);
    if (s.info->wide == 0) { if (onPage) onPage(s.info->id); }
    else if (s.on >= 0) proc_.setValue(s.on, proc_.value(s.on) > 0.5f ? 0.0f : 1.0f);
  } else if (st >= 0 && stations_[size_t(st)] < proc_.bank.size()) proc_.selectPatch(stations_[size_t(st)]);
  else if (!proc_.tuner() && patchArea_.contains(e.getPosition()) && onPatchClick) onPatchClick();
}

}  // namespace gxapp
