#include "Widgets.h"
#include <cmath>
#include "Assets.h"

namespace gxapp {

// ------------------------------------------------------------------------------------------ theme

namespace {
bool gDark = false;
Palette make(bool dark) {
  using C = juce::Colour;
  Palette p;
  if (!dark) {
    p.bg = C(0xffd3d1cc); p.panel = C(0xffecebe7); p.face = C(0xfff8f7f4); p.ink = C(0xff151515); p.ink2 = C(0xff7a7872);
    p.line = C(0x1f151515); p.line2 = C(0x4d151515); p.track = C(0x1f151515);
    p.lcd = C(0xff131312); p.lcd2 = C(0xff222220); p.lcd3 = C(0xff3a3a37); p.hi = C(0xb3ffffff);
  } else {
    p.bg = C(0xff0b0b0b); p.panel = C(0xff1b1b1a); p.face = C(0xff262625); p.ink = C(0xffebe9e4); p.ink2 = C(0xff8a8882);
    p.line = C(0x12ffffff); p.line2 = C(0x33ffffff); p.track = C(0x1affffff);
    p.lcd = C(0xff080808); p.lcd2 = C(0xff1a1a19); p.lcd3 = C(0xff30302e); p.hi = C(0x0affffff);
  }
  p.accent = C(0xffff4f00); p.lcdInk = C(0xffd9d6cf); p.lcdInk2 = C(0xff6f6d68); p.good = C(0xff58c27d);
  return p;
}
Palette gPal = make(false);

juce::Typeface::Ptr face(bool bold) {
  static juce::Typeface::Ptr medium = juce::Typeface::createSystemTypefaceFor(gxassets::JetBrainsMonoMedium_ttf, size_t(gxassets::JetBrainsMonoMedium_ttfSize));
  static juce::Typeface::Ptr heavy = juce::Typeface::createSystemTypefaceFor(gxassets::JetBrainsMonoBold_ttf, size_t(gxassets::JetBrainsMonoBold_ttfSize));
  return bold ? heavy : medium;
}
}  // namespace

const Palette& pal() { return gPal; }
bool isDark() { return gDark; }
void setDark(bool dark) { gDark = dark; gPal = make(dark); }

juce::Font mono(float px, bool bold, float tracking) {
  return juce::Font(juce::FontOptions(face(bold)).withHeight(px * 1.32f).withKerningFactor(tracking));
}
juce::Font sans(float px, bool bold) {
  return juce::Font(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), px * 1.18f, bold ? juce::Font::bold : juce::Font::plain));
}

void drawText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just, juce::Colour colour, const juce::Font& font) {
  g.setColour(colour);
  g.setFont(font);
  g.drawText(text, area, just, true);
}

void drawLabel(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just, juce::Colour colour, float px, float tracking, bool bold) {
  drawText(g, text.toUpperCase(), area, just, colour, mono(px, bold, tracking));
}

Look::Look() { refresh(); }

void Look::refresh() {
  const auto& p = pal();
  setColour(juce::PopupMenu::backgroundColourId, p.panel);
  setColour(juce::PopupMenu::textColourId, p.ink);
  setColour(juce::PopupMenu::highlightedBackgroundColourId, p.ink);
  setColour(juce::PopupMenu::highlightedTextColourId, p.panel);
  setColour(juce::ResizableWindow::backgroundColourId, p.panel);
  setColour(juce::AlertWindow::backgroundColourId, p.panel);
  setColour(juce::AlertWindow::textColourId, p.ink);
  setColour(juce::AlertWindow::outlineColourId, p.line2);
  setColour(juce::TextEditor::backgroundColourId, p.face);
  setColour(juce::TextEditor::textColourId, p.ink);
  setColour(juce::TextEditor::outlineColourId, p.line2);
  setColour(juce::TextEditor::focusedOutlineColourId, p.accent);
  setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(0.35f));
  setColour(juce::TextEditor::highlightedTextColourId, p.ink);
  setColour(juce::CaretComponent::caretColourId, p.accent);
  setColour(juce::Label::textColourId, p.ink);
  setColour(juce::TextButton::buttonColourId, p.panel);
  setColour(juce::TextButton::buttonOnColourId, p.ink);
  setColour(juce::TextButton::textColourOffId, p.ink);
  setColour(juce::TextButton::textColourOnId, p.panel);
  setColour(juce::ComboBox::backgroundColourId, p.face);
  setColour(juce::ComboBox::textColourId, p.ink);
  setColour(juce::ComboBox::outlineColourId, p.line2);
  setColour(juce::ComboBox::arrowColourId, p.ink2);
  setColour(juce::ListBox::backgroundColourId, p.face);
  setColour(juce::ListBox::textColourId, p.ink);
  setColour(juce::ListBox::outlineColourId, p.line2);
  setColour(juce::ScrollBar::thumbColourId, p.ink2);
  setColour(juce::ToggleButton::textColourId, p.ink);
  setColour(juce::ToggleButton::tickColourId, p.accent);
  setColour(juce::ToggleButton::tickDisabledColourId, p.ink2);
  setColour(juce::Slider::thumbColourId, p.accent);
  setColour(juce::Slider::trackColourId, p.ink2);
  setColour(juce::Slider::backgroundColourId, p.track);
  setColour(juce::GroupComponent::textColourId, p.ink2);
  setColour(juce::GroupComponent::outlineColourId, p.line2);
  setColour(juce::TooltipWindow::backgroundColourId, p.ink);
  setColour(juce::TooltipWindow::textColourId, p.panel);
  setColour(juce::TooltipWindow::outlineColourId, p.ink);
}

void Look::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
  g.fillAll(pal().panel);
  g.setColour(pal().line2);
  g.drawRect(0, 0, width, height, 1);
}

void Look::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                             const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour*) {
  const auto& p = pal();
  if (isSeparator) {
    g.setColour(p.line);
    g.fillRect(area.reduced(6, 0).withSizeKeepingCentre(area.getWidth() - 12, 1));
    return;
  }
  auto r = area.toFloat().reduced(1, 0);
  if (isHighlighted && isActive) { g.setColour(p.ink); g.fillRect(r); }
  const juce::Colour ink = !isActive ? p.ink2.withAlpha(0.6f) : isHighlighted ? p.panel : p.ink;
  if (isTicked) { g.setColour(p.accent); g.fillRect(r.getX() + 7, r.getCentreY() - 2.5f, 5.0f, 5.0f); }
  drawText(g, text.toUpperCase(), r.withTrimmedLeft(19).withTrimmedRight(8), juce::Justification::centredLeft, ink, mono(10, false, 0.06f));
  if (shortcut.isNotEmpty()) drawText(g, shortcut, r.withTrimmedRight(8), juce::Justification::centredRight, ink.withAlpha(0.6f), mono(9));
  if (hasSubMenu) drawText(g, juce::String::fromUTF8("\xe2\x80\xba"), r.withTrimmedRight(6), juce::Justification::centredRight, ink, mono(11));
}

void Look::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down) {
  const auto& p = pal();
  auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  const bool on = b.getToggleState() || down;
  g.setColour(on ? p.ink : p.panel);
  g.fillRoundedRectangle(r, 4);
  g.setColour(on ? p.ink : highlighted ? p.ink : p.line2);
  g.drawRoundedRectangle(r, 4, 1);
}

void Look::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical, int thumbStart, int thumbSize, bool over, bool down) {
  g.setColour(pal().ink2.withAlpha(over || down ? 0.7f : 0.4f));
  if (vertical) g.fillRoundedRectangle(float(x) + 2, float(thumbStart), float(width) - 4, float(thumbSize), 2);
  else g.fillRoundedRectangle(float(thumbStart), float(y) + 2, float(thumbSize), float(height) - 4, 2);
}

// ---------------------------------------------------------------------------------------- helpers

float dbOf(float lin) { return 20.0f * std::log10(juce::jmax(1e-6f, lin)); }

juce::Path arcPath(juce::Point<float> c, float r, float a0, float a1) {
  juce::Path p;
  p.addCentredArc(c.x, c.y, r, r, 0, a0, a1, true);
  return p;
}

// ------------------------------------------------------------------------------------------- knob

namespace {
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
  const juce::String text = S(gx::show(def_, v, all.data()));
  const bool dim = def_.dim && def_.dim(all.data());
  if (v == shown_ && label == label_ && text == text_ && dim == dim_) return;
  shown_ = v; label_ = label; text_ = text; dim_ = dim;
  repaint();
}

void Knob::paint(juce::Graphics& g) {
  const auto& p = pal();
  const juce::Colour ink = onLcd ? p.lcdInk : p.ink, ink2 = onLcd ? p.lcdInk2 : p.ink2;
  const juce::Colour track = onLcd ? p.lcd3 : p.track, faceC = onLcd ? p.lcd2 : p.face, edge = onLcd ? p.lcd3 : p.line2;
  auto r = getLocalBounds().toFloat();
  const float alpha = dim_ ? 0.4f : 1.0f;
  drawLabel(g, label_, r.removeFromTop(12), juce::Justification::centred, ink2.withMultipliedAlpha(alpha));
  auto val = r.removeFromBottom(13);
  const float d = juce::jmin(r.getHeight() - 2, r.getWidth() - 4, 40.0f);
  const auto c = r.getCentre();
  const float R = d * 0.5f - 1.5f;
  const float n = gx::toNorm(def_, shown_);
  const float a = kA0 + (kA1 - kA0) * n;

  g.setColour(track.withMultipliedAlpha(alpha));
  g.strokePath(arcPath(c, R, kA0, kA1), juce::PathStrokeType(2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  if (def_.isChoice()) {
    // a tick per option
    const int count = int(def_.opts.size());
    for (int i = 0; i < count; i++) {
      const float t = kA0 + (kA1 - kA0) * float(i) / float(juce::jmax(1, count - 1));
      const auto d0 = juce::Point<float>(std::sin(t), -std::cos(t));
      g.setColour((i == int(std::lround(shown_)) ? p.accent : ink2).withMultipliedAlpha(alpha));
      g.fillEllipse(juce::Rectangle<float>(2.6f, 2.6f).withCentre(c + d0 * R));
    }
  } else {
    const float from = def_.bipolar() ? kA0 + (kA1 - kA0) * gx::toNorm(def_, 0) : kA0;
    g.setColour(p.accent.withMultipliedAlpha(alpha));
    if (std::abs(a - from) > 0.01f)
      g.strokePath(arcPath(c, R, juce::jmin(from, a), juce::jmax(from, a)), juce::PathStrokeType(2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  }
  const float fr = R - 4.5f;
  g.setColour(faceC);
  g.fillEllipse(juce::Rectangle<float>(fr * 2, fr * 2).withCentre(c));
  g.setColour(edge);
  g.drawEllipse(juce::Rectangle<float>(fr * 2, fr * 2).withCentre(c), 1);
  const auto dir = juce::Point<float>(std::sin(a), -std::cos(a));
  g.setColour(ink.withMultipliedAlpha(alpha));
  g.drawLine(juce::Line<float>(c + dir * (fr * 0.3f), c + dir * (fr - 2.5f)), 2);

  const bool hot = dragging_ || (isMouseOver() && !dim_);
  drawText(g, text_.toUpperCase(), val, juce::Justification::centred, (dragging_ ? p.accent : hot ? ink : ink).withMultipliedAlpha(alpha), mono(9.5f, false, 0.02f));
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
  const juce::Colour ink = onLcd ? p.lcdInk : p.ink, ink2 = onLcd ? p.lcdInk2 : p.ink2, back = onLcd ? p.lcd : p.panel;
  const juce::Colour edge = onLcd ? p.lcd3 : p.line2;
  auto r = getLocalBounds().toFloat().reduced(0.5f);
  const float rad = round ? r.getHeight() * 0.5f : 4.0f;
  const bool fill = lit_ || down_;
  if (fill) { g.setColour(accent_ ? p.accent : ink); g.fillRoundedRectangle(r, rad); }
  g.setColour(fill ? (accent_ ? p.accent : ink) : (over_ || dot_ == 2) ? ink : edge);
  g.drawRoundedRectangle(r, rad, 1);
  const juce::Colour text = !isEnabled() ? ink2.withAlpha(0.5f) : fill ? (accent_ ? juce::Colours::white : back) : (over_ ? ink : (dot_ ? ink : ink2.interpolatedWith(ink, 0.45f)));
  auto tr = r;
  if (dot_) {
    auto d = juce::Rectangle<float>(7, 7).withCentre({ r.getX() + 11, r.getCentreY() });
    if (dot_ == 2) { g.setColour(p.accent.withAlpha(0.22f)); g.fillEllipse(d.expanded(3)); }
    g.setColour(dot_ == 2 ? p.accent : edge);
    g.fillEllipse(d);
    tr = r.withTrimmedLeft(15);
  }
  drawLabel(g, text_, tr, juce::Justification::centred, text, px, 0.1f);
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
  g.setColour(onLcd ? p.lcd3 : p.track);
  g.fillRoundedRectangle(r, 1.5f);
  const auto frac = [this](float lin) { return juce::jlimit(0.0f, 1.0f, (dbOf(lin) - floorDb) / -floorDb); };
  const float f = frac(level_), h = frac(hold_);
  const bool hot = dbOf(hold_) > -1.0f;
  g.setColour(hot ? p.accent : onLcd ? p.lcdInk : p.ink);
  if (vertical) {
    g.fillRoundedRectangle(r.withTop(r.getBottom() - r.getHeight() * f), 1.5f);
    if (h > 0.01f) g.fillRect(r.getX(), r.getBottom() - r.getHeight() * h, r.getWidth(), 1.5f);
  } else {
    g.fillRoundedRectangle(r.withWidth(r.getWidth() * f), 1.5f);
    if (h > 0.01f) g.fillRect(r.getX() + r.getWidth() * h - 1.5f, r.getY(), 1.5f, r.getHeight());
  }
}

}  // namespace gxapp
