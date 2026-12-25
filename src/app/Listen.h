// The listening page: the notes and chords being played, a short memory of them, and the likely key.
// Off until switched on. The same view can stand in a window of its own beside the panel; it belongs
// to the page, so it closes with the editor.
#pragma once
#include <memory>
#include <mutex>
#include "Widgets.h"
#include "listener.h"

namespace gxapp {

// Hears on a thread of its own while it runs; hands out copies.
class Ear : private juce::Thread {
 public:
  explicit Ear(gx::ListenTap& tap) : juce::Thread("Listen"), tap_(tap) {}
  ~Ear() override { stop(); }
  void start(double sampleRate);
  void stop();
  bool running() const { return isThreadRunning(); }
  void setRate(double sampleRate) { rate_.store(sampleRate); }
  void clear() { clear_.store(true); }
  bool latest(gx::Listening& out);              // false: nothing new since the last call

 private:
  void run() override;
  gx::ListenTap& tap_;
  gx::Listener listener_;
  std::atomic<double> rate_{ 48000 };
  std::atomic<bool> clear_{ false };
  std::mutex mu_;
  gx::Listening shared_;
  bool fresh_ = false;
};

// What was heard, drawn to fit whatever room there is.
class ListenView : public juce::Component {
 public:
  ListenView();
  void show(const gx::Listening& l);            // repaints only what changed
  void setOn(bool on);
  void setKeyButton(bool there) { keyButton_ = there; useKey_.setVisible(there && on_ && l_.key.known()); }
  void paint(juce::Graphics&) override;
  void resized() override;
  std::function<void()> onStart, onUseKey;

 private:
  enum Zone { Now, Circle, KeyZone, Row, Past, Neck, kZones };
  juce::String signature(Zone z) const;         // changes when the zone has to be redrawn
  void paintNow(juce::Graphics&, juce::Rectangle<float>);
  void paintCircle(juce::Graphics&, juce::Rectangle<float>);
  void paintKey(juce::Graphics&, juce::Rectangle<float>);
  void paintRow(juce::Graphics&, juce::Rectangle<float>);
  void paintPast(juce::Graphics&, juce::Rectangle<float>);
  void paintNeck(juce::Graphics&, juce::Rectangle<float>);

  gx::Listening l_;
  bool on_ = false, keyButton_ = false;
  juce::Rectangle<int> zone_[kZones];
  juce::String drawn_[kZones];
  Btn start_{ "Start listening" }, useKey_{ "Set band" };
};

class ListenPage : public juce::Component {
 public:
  explicit ListenPage(Processor& p);
  ~ListenPage() override;
  void refresh();                               // editor timer, on this page or not
  void paint(juce::Graphics&) override;
  void resized() override;
  void lookAndFeelChanged() override;

  bool on() const { return ear_.running(); }
  void setOn(bool on, bool remember = true);
  void popOut(bool out);                        // to a window of its own, or back
  bool poppedOut() const { return window_ != nullptr; }
  juce::Component* windowView();                // for pictures and the self test
  const gx::Listening& heard() const { return l_; }
  std::function<void(int tonic, bool minor)> onUseKey;     // a button for it appears once a key is known

 private:
  class Window;
  void wire(ListenView& v);
  Processor& proc_;
  Ear ear_;
  gx::Listening l_;
  ListenView view_;
  Btn switch_{ "On" }, clear_{ "Clear" }, windowBtn_{ "Window" };
  std::unique_ptr<Window> window_;
};

}  // namespace gxapp
