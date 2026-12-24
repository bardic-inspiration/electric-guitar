// Pages that slide over the module grid: the patch browser and diagnostics.
#pragma once
#include <functional>
#include "Widgets.h"

namespace gxapp {

class PatchBrowser : public juce::Component {
 public:
  explicit PatchBrowser(Processor& p);
  void sync();                                  // the bank or the selection changed
  void paint(juce::Graphics&) override;
  void resized() override { layout(); }
  void mouseDown(const juce::MouseEvent&) override;
  void mouseDoubleClick(const juce::MouseEvent&) override;
  void mouseMove(const juce::MouseEvent&) override;
  void mouseExit(const juce::MouseEvent&) override { hover_ = -1; repaint(); }
  void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
  std::function<void()> onClose;
  juce::String bank() const { return bank_; }

 private:
  void layout();
  int tileAt(juce::Point<int>) const;
  Processor& proc_;
  juce::String bank_;
  juce::StringArray banks_;
  std::vector<int> shown_;                      // patch indices in the bank on show
  std::vector<juce::Rectangle<int>> bankBox_, tile_;
  juce::Rectangle<int> tiles_;
  int hover_ = -1, scroll_ = 0, contentH_ = 0;
};

class Diagnostics : public juce::Component {
 public:
  explicit Diagnostics(Processor& p);
  void refresh();                               // editor timer
  void paint(juce::Graphics&) override;
  void resized() override;
  void visibilityChanged() override;
  std::function<void()> onClose;

 private:
  Processor& proc_;
  Btn measure_{ "Measure round trip" }, reset_{ "Reset peaks" }, copy_{ "Copy report" }, folder_{ "Open log folder" };
  juce::OwnedArray<Btn> levels_;
  juce::String report_;
  std::vector<std::string> log_;
  int tick_ = 0;
  bool measuring_ = false;
  juce::String measureNote_;
};

}  // namespace gxapp
