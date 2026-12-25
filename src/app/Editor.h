// The panel. A fixed 1200 x 860 layout scaled to whatever size the window is.
#pragma once
#include "Band.h"
#include "Lcd.h"
#include "Listen.h"
#include "ModuleCard.h"
#include "Overlays.h"

namespace gxapp {

class Editor : public juce::AudioProcessorEditor, private juce::Timer, private juce::ChangeListener {
 public:
  static constexpr int kW = 1200, kH = 860;
  explicit Editor(Processor& p);
  ~Editor() override;
  void paint(juce::Graphics&) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress&) override;
  void showBrowser(bool on);
  void showDiagnostics(bool on);
  void showTakes(bool on);
  void showBand(bool on);
  void showListen(bool on);
  void setTheme(bool dark);

 private:
  class Content;
  void timerCallback() override;
  void changeListenerCallback(juce::ChangeBroadcaster*) override { syncPatch(); }
  void syncPatch();
  void savePatch();
  void showPage(juce::Component* page);         // null: the modules
  void toggleRecording();
  void layout();
  void looper(int code);

  Processor& proc_;
  juce::SharedResourcePointer<Look> look_;
  std::unique_ptr<Content> content_;
  juce::TooltipWindow tips_{ this, 600 };
  Lcd lcd_;
  juce::OwnedArray<ModuleCard> cards_;
  PatchBrowser browser_;
  TakesPage takes_;
  Diagnostics diag_;
  BandPage band_;
  ListenPage listen_;
  Btn prev_{ juce::String::fromUTF8("\xe2\x80\xb9") }, next_{ juce::String::fromUTF8("\xe2\x80\xba") }, patch_, sceneA_{ "A" }, sceneB_{ "B" }, save_{ "Save" };
  Btn rec_{ "Rec" }, takesBtn_{ "Takes" }, bandBtn_{ "Band" }, listenBtn_{ "Listen" };
  Btn tuner_{ "Tuner" }, mute_{ "Mute" }, audio_{ "Audio" }, power_{ "PWR" }, diagBtn_{ "Diag" }, theme_{ juce::String::fromUTF8("\xe2\x97\x90") };
  juce::Rectangle<int> grid_;
  int tick_ = 0;
  juce::String status_;
};

}  // namespace gxapp
