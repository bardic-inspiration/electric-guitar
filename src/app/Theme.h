// Look: warm grey panel, near-black ink, one orange accent, monospaced labels. The colour tokens
// are the web version's (css/gx.css), light and dark.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace gxapp {

struct Palette {
  juce::Colour bg, panel, face, ink, ink2, line, line2, track, accent, lcd, lcd2, lcd3, lcdInk, lcdInk2, hi, good;
};

const Palette& pal();
void setDark(bool dark);
bool isDark();

juce::Font mono(float px, bool bold = false, float tracking = 0.0f);   // sizes are CSS-style pixels
juce::Font sans(float px, bool bold = false);

// Small capitals with wide tracking: every label on the panel.
void drawLabel(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just,
               juce::Colour colour, float px = 9.0f, float tracking = 0.12f, bool bold = false);
void drawText(juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification just,
              juce::Colour colour, const juce::Font& font);

// Popup menus, text boxes and dialogs in the same clothes as the panel.
class Look : public juce::LookAndFeel_V4 {
 public:
  Look();
  void refresh();
  juce::Font getPopupMenuFont() override { return mono(10.5f); }
  juce::Font getLabelFont(juce::Label&) override { return mono(11); }
  juce::Font getTextButtonFont(juce::TextButton&, int) override { return mono(10, false, 0.08f); }
  juce::Font getComboBoxFont(juce::ComboBox&) override { return mono(10.5f); }
  juce::Font getAlertWindowTitleFont() override { return sans(15, true); }
  juce::Font getAlertWindowMessageFont() override { return mono(10.5f); }
  juce::Font getAlertWindowFont() override { return mono(10.5f); }
  void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
  void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                         bool hasSubMenu, const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour* textColour) override;
  void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
  void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;
  int getDefaultScrollbarWidth() override { return 8; }
};

}  // namespace gxapp
