// The display: a tuner dial's glass with a lamp behind it, the one lit thing on the panel. Patch
// name, a live scope and readouts; the dial, where the bank's patches are the stations and the
// needle stands at the one you hear; and the signal chain. The tuner takes the place of
// all but the chain and the readouts.
#pragma once
#include <functional>
#include "Widgets.h"
#include "tuner.h"

namespace gxapp {

class Lcd : public juce::Component {
 public:
  explicit Lcd(Processor& p);
  void refresh();                               // editor timer, 30 Hz
  void sync();                                  // the patch or the scene changed
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override;
  std::function<void()> onPatchClick;
  std::function<void(const std::string& id)> onPage;             // the tag of a module that has a page instead of a card

 private:
  void paintGlass(juce::Graphics&);
  void paintPatch(juce::Graphics&, juce::Rectangle<float>);
  void paintScope(juce::Graphics&, juce::Rectangle<float>);
  void paintTuner(juce::Graphics&, juce::Rectangle<float>);
  void paintReadouts(juce::Graphics&, juce::Rectangle<float>);
  void paintDial(juce::Graphics&, juce::Rectangle<float>);
  void paintChain(juce::Graphics&);
  int chainAt(juce::Point<int>) const;
  int stationAt(juce::Point<int>) const;
  float stationX(int k) const;
  bool clickable(juce::Point<int>) const;

  Processor& proc_;
  gx::Tuner tuner_;
  gx::Pitch pitch_;
  float cents_ = 0, range_ = 0.05f;
  int silentFor_ = 0, tick_ = 0, hover_ = -1, hoverStation_ = -1;
  bool flat_ = false, wasTuner_ = false, wasMuted_ = false;
  std::vector<float> in_, out_, tune_;
  std::vector<int> chain_;                      // slots shown in the chain strip
  std::vector<juce::Rectangle<int>> chainBox_;
  std::vector<char> chainOn_;
  std::vector<int> stations_;                   // patches on the dial
  int firstStation_ = 0;                        // its place in the bank
  float needle_ = -1;                           // x; glides to the patch
  juce::Rectangle<int> patchArea_, scopeArea_, readArea_, dialArea_, chainArea_, tuneArea_;
  juce::String lat_, cpu_, bpm_, lvl_;
  bool cpuHot_ = false;
  juce::Image glass_;                           // the lamplight, rendered once per size and density
  float glassScale_ = 0;
};

}  // namespace gxapp
