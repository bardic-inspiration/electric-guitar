#include "Widgets.h"
#include <cmath>

namespace gxapp {

// ---------------------------------------------------------------------------------------- helpers

float dbOf(float lin) { return 20.0f * std::log10(juce::jmax(1e-6f, lin)); }

juce::String number(float v, int decimals) {
  const juce::String s = decimals > 0 ? juce::String(std::abs(v), decimals) : juce::String(juce::roundToInt(std::abs(v)));
  return (v < 0 && s.containsAnyOf("123456789") ? juce::String::fromUTF8("\xe2\x88\x92") : juce::String()) + s;
}

juce::Path arcPath(juce::Point<float> c, float r, float a0, float a1) {
  juce::Path p;
  p.addCentredArc(c.x, c.y, r, r, 0, a0, a1, true);
  return p;
}

// ------------------------------------------------------------------------------------------- knob

namespace {
// "-62dB" reads better as "-62 dB"; words are set in capitals like the legends.
juce::String print(const juce::String& s) {
  const int digit = s.indexOfAnyOf("0123456789");
  if (digit < 0 || digit > 1) return s.toUpperCase();
  for (int i = digit + 1; i < s.length(); i++) {
    if (!juce::CharacterFunctions::isLetter(s[i])) continue;
    return s[i - 1] == ' ' ? s : s.substring(0, i) + " " + s.substring(i);
  }
  return s;
}
constexpr float kA0 = juce::MathConstants<float>::pi * 1.25f, kA1 = juce::MathConstants<float>::pi * 2.75f;   // 270 degree sweep
}

Knob::Knob(Processor& p, int param) : proc_(p), param_(param), def_(*p.engine.param(param).def) {
  setRepaintsOnMouseActivity(true);
  setMouseCursor(def_.isChoice() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::UpDownResizeCursor);
  refresh();
}

void Knob::refresh() {
  const float v = proc_.value(param_);
  const auto& ref = proc_.engine.param(param_);
  const std::vector<float> all = proc_.moduleValues(ref.slot);
  const juce::String label = S(def_.lab ? std::string(def_.lab(all.data())) : def_.label);
  const juce::String shown = S(gx::show(def_, v, all.data())), text = def_.isChoice() ? shown.toUpperCase() : print(shown);
  const bool dim = def_.dim && def_.dim(all.data());
  if (v == shown_ && label == label_ && text == text_ && dim == dim_) return;
  shown_ = v; label_ = label; text_ = text; dim_ = dim;
  repaint();
}

void Knob::paint(juce::Graphics& g) {
  const auto& p = pal();
  const bool hot = dragging_;                                        // in hand: the lamp comes on
  const juce::Colour ink = onLcd ? p.lcdInk : p.ink, ink2 = onLcd ? p.lcdInk2 : p.ink2, lamp = onLcd ? p.lamp : p.accent;
  auto r = getLocalBounds().toFloat();
  const float alpha = hot ? 1.0f : dim_ ? 0.66f : off_ ? 0.75f : 1.0f;
  drawLabel(g, label_, r.removeFromTop(12), juce::Justification::centred, ink2.withMultipliedAlpha(alpha), 9.0f, 0.09f);
  const auto val = r.removeFromBottom(14);
  const float d = juce::jmin(r.getHeight(), r.getWidth() - 2, 46.0f);
  const auto c = r.getCentre().translated(0, 1);
  const float R = d * 0.5f - 1.5f;                                   // the scale around the cap
  const float n = gx::toNorm(def_, shown_);
  const float a = kA0 + (kA1 - kA0) * n;
  const auto at = [c](float angle, float radius) { return c + juce::Point<float>(std::sin(angle), -std::cos(angle)) * radius; };

  if (def_.isChoice()) {
    // a mark per option, the chosen one longer and lit up
    const int count = int(def_.opts.size()), now = int(std::lround(shown_));
    for (int i = 0; i < count; i++) {
      const float t = kA0 + (kA1 - kA0) * float(i) / float(juce::jmax(1, count - 1));
      const bool sel = i == now;
      g.setColour((sel ? (hot ? lamp : ink) : ink2.withMultipliedAlpha(0.7f)).withMultipliedAlpha(alpha));
      g.drawLine(juce::Line<float>(at(t, sel ? R - 3.5f : R - 2.5f), at(t, R + (sel ? 1.0f : 0.0f))), sel ? 2.6f : 1.2f);
    }
  } else {
    const juce::PathStrokeType stroke(2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt);
    g.setColour(onLcd ? p.lcd3 : p.track);
    g.strokePath(arcPath(c, R - 1.0f, kA0, kA1), stroke);
    const float from = def_.bipolar() ? kA0 + (kA1 - kA0) * gx::toNorm(def_, 0) : kA0;
    g.setColour((hot ? lamp : ink.withMultipliedAlpha(0.8f)).withMultipliedAlpha(alpha));
    if (std::abs(a - from) > 0.01f) g.strokePath(arcPath(c, R - 1.0f, juce::jmin(from, a), juce::jmax(from, a)), stroke);
    if (def_.bipolar()) g.drawLine(juce::Line<float>(at(from, R - 2.3f), at(from, R + 2.0f)), 1.4f);     // where nothing changes
  }
  drawKnob(g, c, (R - 5.0f) * 2, a, alpha);
  drawText(g, text_, val, juce::Justification::centred, (hot && (onLcd || isDark()) ? lamp : ink).withMultipliedAlpha(alpha), mono(10.5f, false, 0.01f));
}

void Knob::mouseDown(const juce::MouseEvent& e) {
  moved_ = false;
  if (e.mods.isPopupMenu() || e.mods.isCommandDown()) { proc_.setValue(param_, def_.def); return; }
  if (e.mods.isAltDown() && !def_.isChoice()) { typeValue(); return; }
  startNorm_ = gx::toNorm(def_, proc_.value(param_));
  dragging_ = true;
  proc_.beginGesture(param_);
  repaint();
}

void Knob::mouseDrag(const juce::MouseEvent& e) {
  if (!dragging_) return;
  if (std::abs(e.getDistanceFromDragStartY()) > 2) moved_ = true;
  const float span = def_.isChoice() ? 26.0f * float(juce::jmax(1, int(def_.opts.size()) - 1)) : (e.mods.isShiftDown() ? 900.0f : 170.0f);
  const float n = juce::jlimit(0.0f, 1.0f, startNorm_ - float(e.getDistanceFromDragStartY()) / span);
  proc_.setValue(param_, gx::fit(def_, gx::fromNorm(def_, n)));
  refresh();
}

void Knob::mouseUp(const juce::MouseEvent& e) {
  if (!dragging_) return;
  dragging_ = false;
  proc_.endGesture(param_);
  repaint();
  // a plain click on a choice opens its list
  if (def_.isChoice() && !moved_ && e.getNumberOfClicks() == 1) pickOption();
}

void Knob::mouseDoubleClick(const juce::MouseEvent&) {
  if (def_.isChoice()) return;
  proc_.setValue(param_, def_.def);
  refresh();
}

void Knob::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
  const float dy = w.deltaY * (w.isReversed ? -1.0f : 1.0f);
  if (def_.isChoice() || def_.step > 0) {
    wheel_ += dy * 4.0f;
    if (std::abs(wheel_) < 1.0f) return;
    const float dir = wheel_ > 0 ? 1.0f : -1.0f;
    wheel_ = 0;
    proc_.setValue(param_, gx::fit(def_, proc_.value(param_) + dir * (def_.isChoice() ? 1.0f : def_.step)));
  } else {
    const float n = juce::jlimit(0.0f, 1.0f, gx::toNorm(def_, proc_.value(param_)) + dy * (e.mods.isShiftDown() ? 0.02f : 0.12f));
    proc_.setValue(param_, gx::fit(def_, gx::fromNorm(def_, n)));
  }
  refresh();
}

void Knob::pickOption() {
  juce::PopupMenu m;
  const int cur = int(std::lround(proc_.value(param_)));
  for (int i = 0; i < int(def_.opts.size()); i++) m.addItem(i + 1, S(def_.opts[size_t(i)]), true, i == cur);
  juce::Component::SafePointer<Knob> self(this);
  m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMinimumWidth(90), [self](int r) {
    if (self && r > 0) { self->proc_.setValue(self->param_, float(r - 1)); self->refresh(); }
  });
}

void Knob::typeValue() {
  auto* w = new juce::AlertWindow(label_.toUpperCase(), {}, juce::MessageBoxIconType::NoIcon, getTopLevelComponent());
  w->addTextEditor("v", juce::String(proc_.value(param_), 2));
  w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
  w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
  juce::Component::SafePointer<Knob> self(this);
  w->enterModalState(true, juce::ModalCallbackFunction::create([self, w](int r) {
    if (self && r == 1) { self->proc_.setValue(self->param_, gx::fit(self->def_, w->getTextEditorContents("v").getFloatValue())); self->refresh(); }
  }), true);
}

// ----------------------------------------------------------------------------------------- button

void Btn::mouseUp(const juce::MouseEvent& e) {
  down_ = false;
  repaint();
  if (onClick && getLocalBounds().contains(e.getPosition())) onClick();
}

void Btn::paint(juce::Graphics& g) {
  const auto& p = pal();
  const juce::Colour ink = onLcd ? p.lcdInk : p.ink, ink2 = onLcd ? p.lcdInk2 : p.ink2, lamp = alert_ ? (onLcd ? p.lcdAlert : p.alert) : p.lamp;
  const auto full = getLocalBounds().toFloat();
  // keys in a row share their sides: this one's right edge is the next one's left
  auto r = full.reduced(0.5f).withLeft(joinL ? -0.5f : 0.5f);
  const float rad = round ? r.getHeight() * 0.5f : kKeyR;
  juce::Path shape;
  shape.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), rad, rad, !joinL, !joinR, !joinL, !joinR);
  const bool fill = lit_;
  const juce::Colour body = onLcd ? p.lcd2 : p.key;
  g.setColour(fill ? (accent_ || alert_ ? lamp : onLcd ? ink : p.sel) : down_ ? body.interpolatedWith(ink, 0.24f) : over_ ? body.interpolatedWith(ink, 0.12f) : body);
  g.fillPath(shape);
  g.setColour(onLcd ? p.lcd3 : p.line2);
  g.strokePath(shape, juce::PathStrokeType(1));
  const juce::Colour text = fill ? (alert_ ? (isDark() ? p.onLamp : p.onSel) : accent_ ? p.onLamp : onLcd ? p.lcd : p.onSel) : quiet_ ? ink2 : ink.withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f);
  auto tr = full;
  if (dot_) {
    const auto led = juce::Rectangle<float>(3, 10).withCentre({ full.getX() + 9, full.getCentreY() });
    if (onLcd && dot_ != 2) { g.setColour(p.lcd3); g.fillRoundedRectangle(led, 1.5f); }
    else drawLamp(g, led, dot_ == 2, fill ? text : lamp);
    tr = tr.withTrimmedLeft(11);
  }
  if (icon) { icon(g, tr, text); return; }
  // a menu's arrow is drawn, not typed: fonts disagree about it
  static const juce::String arrow = juce::String::fromUTF8("\xe2\x96\xbe");
  if (text_.endsWith(arrow)) {
    drawChevron(g, { tr.getRight() - 11, tr.getCentreY() + 0.5f }, 3, fill ? text : ink2);
    drawLabel(g, text_.dropLastCharacters(1).trimEnd(), tr.withTrimmedLeft(8).withTrimmedRight(20), juce::Justification::centredLeft, text, px, 0.08f);
  } else drawLabel(g, text_, tr, juce::Justification::centred, text, px, 0.09f, fill);
}

// ------------------------------------------------------------------------------------------ meter

void Meter::push(float peak) {
  const float was = level_, wasHold = hold_;
  level_ = juce::jmax(peak, level_ * 0.82f);
  if (peak >= hold_) { hold_ = peak; holdAge_ = 0; }
  else if (++holdAge_ > 36) hold_ *= 0.9f;
  if (std::abs(level_ - was) > 1e-5f || std::abs(hold_ - wasHold) > 1e-5f) repaint();
}

void Meter::paint(juce::Graphics& g) {
  const auto& p = pal();
  auto r = getLocalBounds().toFloat();
  const bool vertical = r.getHeight() > r.getWidth();
  g.setColour(onLcd ? p.lcd3.withAlpha(0.5f) : p.slot);
  g.fillRoundedRectangle(r, 1.5f);
  const auto frac = [this](float lin) { return juce::jlimit(0.0f, 1.0f, (dbOf(lin) - floorDb) / -floorDb); };
  const float f = frac(level_), h = frac(hold_);
  g.setColour(dbOf(hold_) > -1.0f ? (onLcd ? p.lcdAlert : p.alert) : p.lamp);
  if (vertical) {
    g.fillRoundedRectangle(r.withTop(r.getBottom() - r.getHeight() * f), 1.5f);
    if (h > 0.01f) g.fillRect(r.getX(), r.getBottom() - r.getHeight() * h, r.getWidth(), 1.5f);
  } else {
    g.fillRoundedRectangle(r.withWidth(r.getWidth() * f), 1.5f);
    if (h > 0.01f) g.fillRect(r.getX() + r.getWidth() * h - 1.5f, r.getY(), 1.5f, r.getHeight());
  }
}

}  // namespace gxapp
