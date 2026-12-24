// One module on the panel: bypass, preset list, a picture of what it is doing, and its knobs.
#pragma once
#include "Widgets.h"

namespace gxapp {

class ModuleCard : public juce::Component {
 public:
  ModuleCard(Processor& p, int slot);
  ~ModuleCard() override;
  void refresh();                               // editor timer
  void paint(juce::Graphics&) override;
  void resized() override;
  void mouseDown(const juce::MouseEvent&) override;
  int wide() const { return info_.wide; }
  bool on() const { return on_; }
  void toggle();

 private:
  class Picture;
  void choosePreset();
  juce::String presetName() const;
  void applyPreset(const gx::PresetDef& pr);

  Processor& proc_;
  const int slot_;
  const gx::ModuleInfo& info_;
  const gx::Engine::Slot& s_;
  juce::OwnedArray<Knob> knobs_;
  std::unique_ptr<Picture> pic_;
  Btn preset_;
  juce::OwnedArray<Btn> actions_;
  bool on_ = true;
  std::vector<float> vals_;
  juce::String presetShown_;
};

}  // namespace gxapp
