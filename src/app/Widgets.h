// The panel's controls.
#pragma once
#include <functional>
#include "Processor.h"
#include "Theme.h"

namespace gxapp {

// A dial bound to one engine parameter. Drag up and down (Shift: fine), wheel, double-click for
// the default. Choices step through their options; click the value to pick from a list.
class Knob : public juce::Component, public juce::SettableTooltipClient {
 public:
  Knob(Processor& p, int param);
  void refresh();                         // called by the editor's timer; repaints only on change
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDrag(const juce::MouseEvent&) override;
  void mouseUp(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  void setOff(bool b) { if (b != off_) { off_ = b; repaint(); } }    // its module is bypassed
  bool onLcd = false;                     // drawn on the dark display instead of the panel

 private:
  void pickOption();
  void typeValue();
  Processor& proc_;
  const int param_;
  const gx::ParamDef& def_;
  float shown_ = -1e9f, startNorm_ = 0, wheel_ = 0;
  juce::String label_, text_;             // text_: as printed under the dial
  bool dim_ = false, off_ = false, dragging_ = false, moved_ = false;
};

// A key. `lit` fills it: with bare steel for a page or an option that is chosen, with lamplight if
// it is an accent, red if it is an alert. A text that ends in a down arrow opens a menu.
class Btn : public juce::Component, public juce::SettableTooltipClient {
 public:
  explicit Btn(juce::String text = {}) : text_(std::move(text)) { setMouseCursor(juce::MouseCursor::PointingHandCursor); }
  std::function<void()> onClick;
  void setText(const juce::String& t) { if (t != text_) { text_ = t; repaint(); } }
  void setLit(bool b) { if (b != lit_) { lit_ = b; repaint(); } }
  void setDot(int d) { if (d != dot_) { dot_ = d; repaint(); } }    // 0 none, 1 idle, 2 accent
  void setAccent(bool b) { if (b != accent_) { accent_ = b; repaint(); } }
  void setQuiet(bool b) { if (b != quiet_) { quiet_ = b; repaint(); } }     // belongs to something switched off
  void setAlert(bool b) { if (b != alert_) { alert_ = b; repaint(); } }
  bool lit() const { return lit_; }
  bool onLcd = false, round = false;
  bool joinL = false, joinR = false;      // part of a row of keys without gaps
  std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)> icon;    // instead of the text
  float px = 9.5f;
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent&) override { down_ = true; repaint(); }
  void mouseUp(const juce::MouseEvent& e) override;
  void mouseEnter(const juce::MouseEvent&) override { over_ = true; repaint(); }
  void mouseExit(const juce::MouseEvent&) override { over_ = false; repaint(); }

 private:
  juce::String text_;
  bool lit_ = false, down_ = false, over_ = false, accent_ = false, alert_ = false, quiet_ = false;
  int dot_ = 0;
};

// Level bar with peak hold. Values are linear gain.
class Meter : public juce::Component {
 public:
  void push(float peak);                  // call at the UI rate
  void paint(juce::Graphics&) override;
  bool onLcd = false;
  float floorDb = -60;
 private:
  float level_ = 0, hold_ = 0;
  int holdAge_ = 0;
};

void drawSheet(juce::Graphics& g, juce::Rectangle<int> bounds);   // the background of a page over the module grid
float dbOf(float lin);
juce::String number(float v, int decimals);                        // with a proper minus, and none on a zero
juce::Path arcPath(juce::Point<float> c, float r, float a0, float a1);

}  // namespace gxapp
