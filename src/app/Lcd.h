// The dark display at the top of the panel: patch name, a live scope, readouts, the signal chain
// and, when switched to it, the tuner.
#pragma once
#include <functional>
#include "Widgets.h"
#include "tuner.h"

namespace gxapp {

class Lcd : public juce::Component {
 public:
  explicit Lcd(Processor& p);
  void refresh();                               // editor timer, 30 Hz
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  std::function<void()> onPatchClick;

 private:
  void paintPatch(juce::Graphics&, juce::Rectangle<float>);
  void paintScope(juce::Graphics&, juce::Rectangle<float>);
  void paintTuner(juce::Graphics&, juce::Rectangle<float>);
  void paintReadouts(juce::Graphics&, juce::Rectangle<float>);
  void paintChain(juce::Graphics&, juce::Rectangle<float>);
  int chainAt(juce::Point<int>) const;

  Processor& proc_;
  gx::Tuner tuner_;
  gx::Pitch pitch_;
  float cents_ = 0, range_ = 0.05f;
  int silentFor_ = 0, tick_ = 0, hover_ = -1;
  std::vector<float> in_, out_, tune_;
  std::vector<int> chain_;                      // slots shown in the chain strip
  std::vector<juce::Rectangle<int>> chainBox_;
  std::vector<char> chainOn_;
  juce::Rectangle<int> patchArea_, scopeArea_, readArea_, chainArea_;
  juce::String lat_, cpu_, bpm_, lvl_;
  bool cpuHot_ = false;
};

}  // namespace gxapp
