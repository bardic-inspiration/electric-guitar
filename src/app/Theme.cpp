#include "Theme.h"
#include <cmath>
#include "Assets.h"

namespace gxapp {

// ---------------------------------------------------------------------------------------- colours

namespace {
bool gDark = true;
Palette make(bool dark) {
  using C = juce::Colour;
  const C black = juce::Colours::black, white = juce::Colours::white;
  Palette p;
  if (dark) {
    p.bg = C(0xff07090b); p.panel = C(0xff1d2227); p.face = C(0xff2b3138);
    p.ink = C(0xffe8ecef); p.ink2 = C(0xffa6b1bb);
    p.line = black.withAlpha(0.55f); p.line2 = C(0xffb4c4d4).withAlpha(0.30f); p.track = black.withAlpha(0.48f); p.hi = C(0xffd6e4f2).withAlpha(0.13f);
    p.accent = C(0xffffb74a); p.alert = C(0xffff6a55); p.onLamp = C(0xff1c1204);
    p.key = C(0xff12161a); p.sel = C(0xffa9b6c1); p.onSel = C(0xff0c0f12); p.well = C(0xff12161a); p.slot = C(0xff0f1215); p.cap = C(0xff15191d);
  } else {
    p.bg = C(0xff5d656c); p.panel = C(0xffc1c6ca); p.face = C(0xffd9dde0);
    p.ink = C(0xff14181c); p.ink2 = C(0xff363f47);
    p.line = black.withAlpha(0.26f); p.line2 = C(0xff20282f).withAlpha(0.45f); p.track = C(0xff20282f).withAlpha(0.24f); p.hi = white.withAlpha(0.75f);
    p.accent = C(0xffa85600); p.alert = C(0xff9c1a10); p.onLamp = C(0xff1c1204);
    p.key = C(0xffe7eaec); p.sel = C(0xff2b333a); p.onSel = C(0xfff2f5f7); p.well = C(0xffe9ecee); p.slot = C(0xff2b333a); p.cap = C(0xff23282d);
  }
  // the glass is the same at any hour, and so are the pointers
  p.lamp = C(0xffffb74a); p.good = C(0xff8fd6a0); p.capInk = C(0xfff2f5f7);
  p.lcd = C(0xff0b0907); p.lcd2 = C(0xff1a140c); p.lcd3 = C(0xff5a4a31); p.lcdInk = C(0xfff7e4c3); p.lcdInk2 = C(0xffc3a676); p.lcdAlert = C(0xffff6a55);
  return p;
}
Palette gPal = make(true);

juce::Typeface::Ptr face(bool bold) {
  static juce::Typeface::Ptr medium = juce::Typeface::createSystemTypefaceFor(gxassets::BarlowSemiCondensedMedium_ttf, size_t(gxassets::BarlowSemiCondensedMedium_ttfSize));
  static juce::Typeface::Ptr heavy = juce::Typeface::createSystemTypefaceFor(gxassets::BarlowSemiCondensedSemiBold_ttf, size_t(gxassets::BarlowSemiCondensedSemiBold_ttfSize));
  return bold ? heavy : medium;
}

struct Tile { juce::uint32 colour; int grain; juce::Image image; };
struct Cap { int px; bool dark; juce::Image image; };
std::vector<Tile> gTiles;               // both on the message thread only, emptied with the last Look
std::vector<Cap> gCaps;
}  // namespace

const Palette& pal() { return gPal; }
bool isDark() { return gDark; }
void setDark(bool dark) { gDark = dark; gPal = make(dark); gTiles.clear(); }

// ------------------------------------------------------------------------------------------- text

juce::Font mono(float px, bool bold, float tracking) {
  return juce::Font(juce::FontOptions(face(bold)).withPointHeight(px * 1.1f).withKerningFactor(tracking).withFeatureEnabled("tnum"));
}
juce::Font sans(float px, bool bold) { return juce::Font(juce::FontOptions(face(bold)).withPointHeight(px * 1.1f)); }

void drawText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just, juce::Colour colour, const juce::Font& font) {
  g.setColour(colour);
  g.setFont(font);
  g.drawText(text, area, just, true);
}

void drawLabel(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just, juce::Colour colour, float px, float tracking, bool bold) {
  drawText(g, text.toUpperCase(), area, just, colour, mono(px, bold, tracking * 0.7f));
}

// ------------------------------------------------------------------------------------------ steel

namespace {
// Brushed one way: every row is one stroke, brighter or darker as a whole, with long soft changes
// along it. Seamless from right to left, so it can be tiled.
juce::Image brush(juce::Colour base, int grain) {
  constexpr int W = 1024, H = 384;
  juce::Image img(juce::Image::RGB, W, H, false);
  juce::Image::BitmapData px(img, juce::Image::BitmapData::writeOnly);
  juce::Random rnd(1938);
  const auto noise = [&rnd] { return rnd.nextFloat() + rnd.nextFloat() + rnd.nextFloat() - 1.5f; };
  const float slowK = std::exp(-1.0f / (240.0f * float(grain))), fastK = std::exp(-1.0f / (28.0f * float(grain)));
  const float slowG = std::sqrt(1 - slowK * slowK), fastG = std::sqrt(1 - fastK * fastK);
  const float depth = base.getPerceivedBrightness() > 0.5f ? 4.8f : 3.4f;     // in 8-bit steps
  std::vector<float> row(W), n(W);
  for (int y = 0; y < H; y++) {
    if (y % grain == 0) {
      const float stroke = noise() * 0.7f;
      float slow = 0, fast = 0;
      for (auto& v : n) v = noise();
      for (int pass = 0; pass < 2; pass++)              // the second time round starts where the first ended
        for (int x = 0; x < W; x++) {
          slow = slow * slowK + n[size_t(x)] * slowG;
          fast = fast * fastK + n[size_t(x)] * fastG;
          row[size_t(x)] = (stroke + slow * 0.9f + fast * 0.45f) * depth;
        }
    }
    for (int x = 0; x < W; x++) {
      const float v = row[size_t(x)] + rnd.nextFloat();
      const auto c = [v](juce::uint8 b) { return juce::uint8(juce::jlimit(0.0f, 255.0f, float(b) + v)); };
      px.setPixelColour(x, y, juce::Colour(c(base.getRed()), c(base.getGreen()), c(base.getBlue())));
    }
  }
  return img;
}

const juce::Image& steel(juce::Colour base, float scale) {
  const int grain = juce::jlimit(1, 3, int(scale * 0.7f + 0.3f));
  for (const auto& t : gTiles) if (t.colour == base.getARGB() && t.grain == grain) return t.image;
  if (gTiles.size() >= 9) gTiles.erase(gTiles.begin());
  gTiles.push_back({ base.getARGB(), grain, brush(base, grain) });
  return gTiles.back().image;
}
}  // namespace

bool touches(const juce::Graphics& g, juce::Rectangle<float> area) { return g.getClipBounds().toFloat().intersects(area); }

void fillSteel(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour base, int cut) {
  const float s = juce::jmax(0.1f, g.getInternalContext().getPhysicalPixelScaleFactor());
  g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);          // pixel for pixel, never blurred
  g.setFillType(juce::FillType(steel(base, s), juce::AffineTransform::translation(-float(cut % 8) * 113.0f, -float(cut % 8) * 47.0f).scaled(1.0f / s).translated(area.getPosition())));
  if (const auto clip = g.getClipBounds(); radius <= 0 || area.reduced(radius).contains(clip.toFloat())) g.fillRect(area.getSmallestIntegerContainer().getIntersection(clip));
  else g.fillRoundedRectangle(area, radius);
  g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
}

void drawPlate(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base, float radius, int cut) {
  fillSteel(g, area, radius, base, cut);
  if (area.reduced(radius).contains(g.getClipBounds().toFloat())) return;      // a repaint in the middle has no edge
  juce::ColourGradient edge(pal().hi, 0, area.getY(), juce::Colours::black.withAlpha(gDark ? 0.45f : 0.22f), 0, area.getBottom(), false);
  edge.addColour(juce::jmin(0.4, double(radius * 2 / area.getHeight())), pal().hi.withMultipliedAlpha(0.45f));
  g.setGradientFill(edge);
  g.drawRoundedRectangle(area.reduced(0.5f), radius - 0.5f, 1);
}

void drawWell(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, float radius) {
  g.setColour(fill);
  g.fillRoundedRectangle(area, radius);
  g.setGradientFill(juce::ColourGradient(juce::Colours::black.withAlpha(gDark ? 0.7f : 0.45f), 0, area.getY(), pal().hi, 0, area.getBottom(), false));
  g.drawRoundedRectangle(area.reduced(0.5f), radius, 1);
}

void drawSeam(juce::Graphics& g, juce::Rectangle<float> r) {
  const bool across = r.getWidth() > r.getHeight();
  g.setColour(pal().line);
  g.fillRect(across ? r.withHeight(1) : r.withWidth(1));
  g.setColour(pal().hi.withMultipliedAlpha(0.6f));
  g.fillRect(across ? r.withHeight(1).translated(0, 1) : r.withWidth(1).translated(1, 0));
}

void drawChevron(juce::Graphics& g, juce::Point<float> c, float size, juce::Colour colour, int quarterTurns) {
  juce::Path p;
  p.startNewSubPath(-size, -size * 0.5f);
  p.lineTo(0, size * 0.5f);
  p.lineTo(size, -size * 0.5f);
  g.setColour(colour);
  g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt),
               juce::AffineTransform::rotation(float(quarterTurns) * juce::MathConstants<float>::halfPi).translated(c));
}

void drawLamp(juce::Graphics& g, juce::Rectangle<float> r, bool on, juce::Colour colour) {
  const float rad = juce::jmin(1.5f, r.getHeight() * 0.5f);
  if (on) {
    // at night it lights the steel around it; by day it needs an outline
    g.setColour(gDark ? colour.withMultipliedAlpha(0.20f) : pal().slot);
    g.fillRoundedRectangle(r.expanded(gDark ? 2.5f : 1.0f), rad + (gDark ? 2.5f : 1.0f));
    g.setColour(colour);
    g.fillRoundedRectangle(r, rad);
  } else {
    g.setColour(pal().track);
    g.fillRoundedRectangle(r, rad);
    g.setColour(pal().line2);
    g.drawRoundedRectangle(r.reduced(0.5f), rad, 1);
  }
}

namespace {
// The cap: black anodised metal turned on a lathe, so it catches the light in two soft wedges, with
// a bevelled rim. The light does not turn with the knob, so one picture serves every position.
const juce::Image& capImage(int px) {
  for (const auto& c : gCaps) if (c.px == px && c.dark == isDark()) return c.image;
  if (gCaps.size() >= 6) gCaps.erase(gCaps.begin());
  juce::Image img(juce::Image::ARGB, px, px, true);
  {
    juce::Image::BitmapData d(img, juce::Image::BitmapData::writeOnly);
    const juce::Colour base = pal().cap, seat = juce::Colours::black.withAlpha(isDark() ? 0.75f : 0.55f);
    const float R = float(px) * 0.5f, body = R * 0.94f, rim = R * 0.80f;
    for (int y = 0; y < px; y++)
      for (int x = 0; x < px; x++) {
        const float dx = float(x) + 0.5f - R, dy = float(y) + 0.5f - R, r = std::sqrt(dx * dx + dy * dy);
        if (r > R + 0.5f) continue;
        const float up = r > 0 ? -dy / r : 0;
        const float wedge = std::pow(std::abs(std::cos(std::atan2(dy, dx) - 0.9f)), 6.0f);
        const float light = r > rim ? 0.05f + 0.20f * juce::jmax(0.0f, up) : 0.02f + 0.11f * wedge * juce::jmin(1.0f, r / rim * 1.6f);
        const juce::Colour top = base.interpolatedWith(juce::Colours::white, light);
        const float in = juce::jlimit(0.0f, 1.0f, body - r + 0.5f), edge = juce::jlimit(0.0f, 1.0f, R - r + 0.5f);
        d.setPixelColour(x, y, seat.withMultipliedAlpha(edge).overlaidWith(top.withAlpha(in)));
      }
  }
  gCaps.push_back({ px, isDark(), img });
  return gCaps.back().image;
}
}  // namespace

void drawKnob(juce::Graphics& g, juce::Point<float> c, float diameter, float angle, float alpha) {
  const float s = juce::jmax(0.1f, g.getInternalContext().getPhysicalPixelScaleFactor());
  const int px = juce::roundToInt(diameter * s);
  g.setOpacity(1.0f);
  g.drawImageTransformed(capImage(px), juce::AffineTransform::translation(-float(px) * 0.5f, -float(px) * 0.5f).scaled(diameter / float(px)).translated(c));
  const float r = diameter * 0.5f;
  juce::Path p;
  p.addRoundedRectangle(-1.25f, -r * 0.90f, 2.5f, r * 0.62f, 1.0f);
  g.setColour(pal().capInk.withMultipliedAlpha(alpha));
  g.fillPath(p, juce::AffineTransform::rotation(angle).translated(c));
}

// ------------------------------------------------------------------------------------- JUCE's own

Look::Look() { setDefaultSansSerifTypeface(face(false)); refresh(); }
Look::~Look() { gTiles.clear(); gCaps.clear(); }

void Look::refresh() {
  const auto& p = pal();
  const juce::Colour none = juce::Colours::transparentBlack;
  setColour(juce::PopupMenu::backgroundColourId, p.panel.withAlpha(0.996f));   // not opaque, so the corners can be round
  setColour(juce::PopupMenu::textColourId, p.ink);
  setColour(juce::PopupMenu::highlightedBackgroundColourId, p.sel);
  setColour(juce::PopupMenu::highlightedTextColourId, p.onSel);
  setColour(juce::ResizableWindow::backgroundColourId, p.panel);
  setColour(juce::AlertWindow::backgroundColourId, p.face);
  setColour(juce::AlertWindow::textColourId, p.ink);
  setColour(juce::AlertWindow::outlineColourId, p.line2);
  setColour(juce::TextEditor::backgroundColourId, p.well);
  setColour(juce::TextEditor::textColourId, p.ink);
  setColour(juce::TextEditor::outlineColourId, p.line2);
  setColour(juce::TextEditor::focusedOutlineColourId, p.accent);
  setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(0.35f));
  setColour(juce::TextEditor::highlightedTextColourId, p.ink);
  setColour(juce::CaretComponent::caretColourId, p.accent);
  setColour(juce::Label::textColourId, p.ink);
  setColour(juce::TextButton::buttonColourId, p.key);
  setColour(juce::TextButton::buttonOnColourId, p.sel);
  setColour(juce::TextButton::textColourOffId, p.ink);
  setColour(juce::TextButton::textColourOnId, p.onSel);
  setColour(juce::ComboBox::backgroundColourId, p.key);
  setColour(juce::ComboBox::textColourId, p.ink);
  setColour(juce::ComboBox::outlineColourId, p.line2);
  setColour(juce::ComboBox::arrowColourId, p.ink2);
  setColour(juce::ListBox::backgroundColourId, p.well);
  setColour(juce::ListBox::textColourId, p.ink);
  setColour(juce::ListBox::outlineColourId, none);
  setColour(juce::ScrollBar::thumbColourId, p.ink2);
  setColour(juce::ToggleButton::textColourId, p.ink);
  setColour(juce::ToggleButton::tickColourId, p.accent);
  setColour(juce::ToggleButton::tickDisabledColourId, p.ink2);
  setColour(juce::Slider::thumbColourId, p.accent);
  setColour(juce::Slider::trackColourId, p.ink2);
  setColour(juce::Slider::backgroundColourId, p.track);
  setColour(juce::GroupComponent::textColourId, p.ink2);
  setColour(juce::GroupComponent::outlineColourId, p.line2);
  setColour(juce::TooltipWindow::backgroundColourId, p.key);
  setColour(juce::TooltipWindow::textColourId, p.ink);
  setColour(juce::TooltipWindow::outlineColourId, p.line2);
}

void Look::drawPopupMenuBackground(juce::Graphics& g, int width, int height) {
  const auto r = juce::Rectangle<int>(width, height).toFloat();
  drawPlate(g, r, pal().panel, kKeyR);
  g.setColour(pal().line2);
  g.drawRoundedRectangle(r.reduced(0.5f), kKeyR, 1);
}

void Look::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                             const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour*) {
  const auto& p = pal();
  if (isSeparator) {
    drawSeam(g, area.toFloat().withSizeKeepingCentre(float(area.getWidth()) - 14, 2));
    return;
  }
  auto r = area.toFloat().reduced(3, 0);
  if (isHighlighted && isActive) { g.setColour(p.sel); g.fillRoundedRectangle(r, 2); }
  const juce::Colour ink = !isActive ? p.ink2.withAlpha(0.7f) : isHighlighted ? p.onSel : p.ink;
  if (isTicked) drawLamp(g, juce::Rectangle<float>(3, 10).withCentre({ r.getX() + 7, r.getCentreY() }), true);
  gxapp::drawLabel(g, text, r.withTrimmedLeft(17).withTrimmedRight(8), juce::Justification::centredLeft, ink, 10.5f, 0.06f, isTicked);
  if (shortcut.isNotEmpty()) drawText(g, shortcut, r.withTrimmedRight(8), juce::Justification::centredRight, ink.withAlpha(0.75f), mono(10));
  if (hasSubMenu) drawChevron(g, { r.getRight() - 9, r.getCentreY() }, 3, ink, 3);
}

void Look::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted, bool down) {
  const auto& p = pal();
  const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
  g.setColour(b.getToggleState() ? p.sel : p.key.interpolatedWith(p.ink, down ? 0.24f : highlighted ? 0.12f : 0.0f));
  g.fillRoundedRectangle(r, kKeyR);
  g.setColour(b.hasKeyboardFocus(false) ? p.ink : p.line2);
  g.drawRoundedRectangle(r, kKeyR, 1);
}

void Look::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool) {
  const juce::Colour c = b.getToggleState() ? pal().onSel : pal().ink;
  drawText(g, b.getButtonText().toUpperCase(), b.getLocalBounds().toFloat(), juce::Justification::centred, c.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.5f), getTextButtonFont(b, b.getHeight()));
}

void Look::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) {
  const auto& p = pal();
  const auto r = juce::Rectangle<int>(width, height).toFloat().reduced(0.5f);
  g.setColour(p.key.interpolatedWith(p.ink, box.isMouseOver(true) ? 0.12f : 0.0f));
  g.fillRoundedRectangle(r, kKeyR);
  g.setColour(p.line2);
  g.drawRoundedRectangle(r, kKeyR, 1);
  drawChevron(g, { float(width) - 14, float(height) * 0.5f }, 3.5f, p.ink2.withMultipliedAlpha(box.isEnabled() ? 1.0f : 0.5f));
}

void Look::drawTickBox(juce::Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool, bool) {
  drawLamp(g, juce::Rectangle<float>(x, y, w, h).withSizeKeepingCentre(9, 9), ticked, pal().lamp.withMultipliedAlpha(enabled ? 1.0f : 0.5f));
}

void Look::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down) {
  const float h = float(b.getHeight());
  drawTickBox(g, b, 0, 0, 18, h, b.getToggleState(), b.isEnabled(), highlighted, down);
  drawText(g, b.getButtonText(), b.getLocalBounds().toFloat().withTrimmedLeft(20), juce::Justification::centredLeft, pal().ink.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.6f), mono(11.5f));
}

void Look::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& e) {
  const juce::Colour c = e.findColour(juce::TextEditor::backgroundColourId);
  if (!c.isTransparent()) { g.setColour(c); g.fillRoundedRectangle(juce::Rectangle<int>(width, height).toFloat(), kKeyR); }
}

void Look::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& e) {
  if (!e.isEnabled() || e.findColour(juce::TextEditor::outlineColourId).isTransparent()) return;
  const bool focus = e.hasKeyboardFocus(true) && !e.isReadOnly();
  g.setColour(focus ? pal().accent : pal().line2);
  g.drawRoundedRectangle(juce::Rectangle<int>(width, height).toFloat().reduced(0.5f), kKeyR, 1);
}

void Look::drawAlertBox(juce::Graphics& g, juce::AlertWindow& w, const juce::Rectangle<int>&, juce::TextLayout& text) {
  drawPlate(g, w.getLocalBounds().toFloat(), pal().face, 0.6f);        // the window itself is square and opaque
  g.setColour(pal().line2);
  g.drawRect(w.getLocalBounds());
  text.draw(g, w.getLocalBounds().withTrimmedTop(24).withTrimmedBottom(getAlertWindowButtonHeight() + 20).toFloat());
}

void Look::drawLevelMeter(juce::Graphics& g, int width, int height, float level) {
  const auto r = juce::Rectangle<int>(width, height).toFloat().withSizeKeepingCentre(float(width), 6.0f);
  g.setColour(pal().slot);
  g.fillRoundedRectangle(r, 1.5f);
  g.setColour(level > 0.95f ? pal().alert : pal().lamp);
  g.fillRoundedRectangle(r.withWidth(r.getWidth() * juce::jlimit(0.0f, 1.0f, level)), 1.5f);
}

void Look::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height, bool vertical, int thumbStart, int thumbSize, bool over, bool down) {
  g.setColour(pal().ink2.withAlpha(over || down ? 0.95f : 0.6f));
  if (vertical) g.fillRoundedRectangle(float(x) + 2, float(thumbStart), float(width) - 4, float(thumbSize), 1.5f);
  else g.fillRoundedRectangle(float(thumbStart), float(y) + 2, float(thumbSize), float(height) - 4, 1.5f);
}

void Look::drawCornerResizer(juce::Graphics& g, int w, int h, bool over, bool dragging) {
  g.setColour(pal().ink2.withAlpha(over || dragging ? 1.0f : 0.5f));
  for (float k : { 0.35f, 0.65f }) g.drawLine(float(w) * k, float(h) - 3, float(w) - 3, float(h) * k, 1.0f);
}

namespace {
juce::TextLayout tip(const juce::String& text) {
  juce::AttributedString s;
  s.setJustification(juce::Justification::centredLeft);
  s.append(text, mono(11), pal().ink);
  juce::TextLayout t;
  t.createLayout(s, 360);
  return t;
}
}  // namespace

juce::Rectangle<int> Look::getTooltipBounds(const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> parent) {
  const auto t = tip(text);
  const int w = int(std::ceil(t.getWidth())) + 18, h = int(std::ceil(t.getHeight())) + 10;
  return juce::Rectangle<int>(pos.x > parent.getCentreX() ? pos.x - w - 10 : pos.x + 18, pos.y > parent.getCentreY() ? pos.y - h - 8 : pos.y + 14, w, h).constrainedWithin(parent);
}

void Look::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height) {
  const auto r = juce::Rectangle<int>(width, height);
  g.fillAll(pal().key);
  g.setColour(pal().line2);
  g.drawRect(r);
  tip(text).draw(g, r.toFloat().reduced(9, 5));
}

}  // namespace gxapp
