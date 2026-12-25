// The backing band's page: pick a beat and a bassline (or a style, which is both), set tempo, key
// and chords, play along. Everything is a host parameter; the page only shows and sets them.
#pragma once
#include "Widgets.h"

namespace gxapp {

// A grid of choices, read down the columns: a name, optionally how hard it hits and a small figure.
// The choice that is waiting for the next bar line is outlined, the one that sounds is filled.
class PickGrid : public juce::Component, public juce::SettableTooltipClient {
 public:
  struct Item { juce::String name, side; int energy = 0; };
  PickGrid(std::vector<Item> items, int cols, bool down, float px) : items_(std::move(items)), cols_(cols), down_(down), px_(px) {}
  std::function<void(int)> onPick;
  std::function<juce::String(int)> tip;
  void setItems(std::vector<Item> items) { items_ = std::move(items); repaint(); }
  void show(int chosen, int sounding) { if (chosen != chosen_ || sounding != sounding_) { chosen_ = chosen; sounding_ = sounding; repaint(); } }
  void paint(juce::Graphics&) override;
  void mouseDown(const juce::MouseEvent& e) override { const int i = at(e.getPosition()); if (i >= 0 && onPick) onPick(i); }
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override { hover_ = -1; repaint(); }

 private:
  juce::Rectangle<float> box(int i) const;
  int at(juce::Point<int> p) const;
  std::vector<Item> items_;
  int cols_, chosen_ = -1, sounding_ = -1, hover_ = -1;
  bool down_;
  float px_;
};

// Two bars of what is playing: chords above, then cymbals, snare, kick and toms, and the bass.
class BandDisplay : public juce::Component {
 public:
  explicit BandDisplay(Processor& p);
  void refresh(bool visible);
  void paint(juce::Graphics&) override;

 private:
  float meter(int k) const { return proc_.engine.module(slot_).meter[size_t(k)].load(std::memory_order_relaxed); }
  Processor& proc_;
  const int slot_;
  std::vector<float> seen_;
};

class BandPage : public juce::Component {
 public:
  explicit BandPage(Processor& p);
  void refresh();                               // editor timer
  void paint(juce::Graphics&) override;
  void resized() override;
  void useKey(int tonic, bool minor);           // C = 0
  void toggle();                                // play / stop
  void pickStyle(int i);
  bool playing() const;                         // or counting in

 private:
  int choice(const char* id) const { return int(std::lround(proc_.value(id))); }
  Processor& proc_;
  const int slot_;
  BandDisplay display_;
  Btn play_{ "Play" }, tap_{ "Tap" }, drumsOn_{ "Drums" }, bassOn_{ "Bass" }, major_{ "Major" }, minor_{ "Minor" };
  PickGrid styles_, beats_, basses_, chords_;
  juce::OwnedArray<Btn> keys_;
  juce::OwnedArray<Knob> knobs_;                // tempo, count, fills, click; drums level, kit; bass level, tone
  juce::Rectangle<int> drumHead_, bassHead_;
  float bpmNext_ = 0;                           // a style's tempo, waiting for the bar line with the rest of it
  float bpmWas_ = 0;                            // the tempo when it was picked
  float pos_ = 0;                               // in the bar, when last seen
  bool wasMinor_ = false;
};

}  // namespace gxapp
