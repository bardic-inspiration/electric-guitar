// Look: a radio console at midnight. Plates of brushed blue-grey steel, hairline seams, engraved
// legends, black keys and knobs, and one lit thing: the display's dial glass with a lamp behind it.
// The light theme is the same console by day.
//
//   lamp, accent   lamplight, the only warm hue. Only for what is live: a module that is switched
//                  on, a level, the trace, the setting under your hand. lamp fills something dark;
//                  accent draws on steel, and is deeper by day.
//   alert          recording, muted, clipped, failed
//   ink, ink2      everything that is set but standing still: values and pointers; legends
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace gxapp {

struct Palette {
  juce::Colour bg;                      // behind the plates: seams and the foot
  juce::Colour panel, face;             // steel: a page or a module that is off; a module that is on
  juce::Colour ink, ink2;               // on steel: values; legends
  juce::Colour line, line2;             // an engraved line; an outline
  juce::Colour track;                   // the empty part of a bar or an arc
  juce::Colour accent;
  juce::Colour lcd, lcd2, lcd3;         // the glass; a cell on it; its unlit lines
  juce::Colour lcdInk, lcdInk2, lcdAlert;
  juce::Colour hi, good;                // the lit edge of a plate; in tune
  juce::Colour lamp, alert, onLamp;     // onLamp: text on a lamp
  juce::Colour key, sel, onSel;         // a button; one that is chosen, and its text
  juce::Colour well, slot;              // sunken lists and text boxes; the slot a level moves in
  juce::Colour cap, capInk;             // a knob and its pointer
};

const Palette& pal();
void setDark(bool dark);
bool isDark();

// One family throughout, Barlow Semi Condensed: drawn after engraved plates, and narrow enough for
// a full panel. mono has figures of equal width, so a changing value stands still.
juce::Font mono(float px, bool bold = false, float tracking = 0.0f);   // sizes are CSS-style pixels
juce::Font sans(float px, bool bold = false);

// Small capitals with wide tracking: every label on the panel.
void drawLabel(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just,
               juce::Colour colour, float px = 9.0f, float tracking = 0.12f, bool bold = false);
void drawText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just,
              juce::Colour colour, const juce::Font& font);

// Steel. The grain is rendered once per colour and pixel density, then tiled.
constexpr float kPlateR = 5.0f, kKeyR = 3.0f;                          // corner radii
// cut picks another piece of the sheet, so that neighbours do not match.
void fillSteel(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour base, int cut = 0);
void drawPlate(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour base, float radius = kPlateR, int cut = 0);   // steel with a machined edge
void drawWell(juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, float radius = kKeyR);      // something sunk into a plate
void drawSeam(juce::Graphics& g, juce::Rectangle<float> line);         // an engraved line: one pixel dark, one lit
void drawChevron(juce::Graphics& g, juce::Point<float> centre, float size, juce::Colour colour, int quarterTurns = 0);   // 0 points down
void drawKnob(juce::Graphics& g, juce::Point<float> centre, float diameter, float angle, float alpha = 1.0f);          // a cap and its pointer
void drawLamp(juce::Graphics& g, juce::Rectangle<float> r, bool on, juce::Colour colour = pal().lamp);
bool touches(const juce::Graphics& g, juce::Rectangle<float> area);    // false: outside what is being repainted

// Popup menus, text boxes, dialogs and the audio settings in the same clothes as the panel.
class Look : public juce::LookAndFeel_V4 {
 public:
  Look();
  ~Look() override;
  void refresh();
  juce::Font getPopupMenuFont() override { return mono(11.0f); }
  juce::Font getLabelFont(juce::Label&) override { return mono(11.5f); }
  juce::Font getTextButtonFont(juce::TextButton&, int) override { return mono(10.5f, true, 0.06f); }
  juce::Font getComboBoxFont(juce::ComboBox&) override { return mono(11.5f); }
  juce::Font getAlertWindowTitleFont() override { return sans(17, true); }
  juce::Font getAlertWindowMessageFont() override { return mono(12); }
  juce::Font getAlertWindowFont() override { return mono(11.5f); }
  int getAlertWindowButtonHeight() override { return 28; }
  void drawAlertBox(juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
  void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
  void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                         bool hasSubMenu, const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour) override;
  void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
  void drawButtonText(juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;
  void drawComboBox(juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
  void drawTickBox(juce::Graphics&, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool highlighted, bool down) override;
  void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
  void fillTextEditorBackground(juce::Graphics&, int width, int height, juce::TextEditor&) override;
  void drawTextEditorOutline(juce::Graphics&, int width, int height, juce::TextEditor&) override;
  void drawLevelMeter(juce::Graphics&, int width, int height, float level) override;
  void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;
  void drawCornerResizer(juce::Graphics&, int w, int h, bool over, bool dragging) override;
  juce::Rectangle<int> getTooltipBounds(const juce::String& text, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
  void drawTooltip(juce::Graphics&, const juce::String& text, int width, int height) override;
  int getDefaultScrollbarWidth() override { return 8; }
};

}  // namespace gxapp
