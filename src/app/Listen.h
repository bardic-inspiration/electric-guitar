// The listening page: the notes and chords being played, a short memory of them, and the likely key.
#pragma once
#include "Widgets.h"

namespace gxapp {

class ListenPage : public juce::Component {
 public:
  explicit ListenPage(Processor& p);
  void refresh();                               // editor timer
  void paint(juce::Graphics&) override;

 private:
  Processor& proc_;
};

}  // namespace gxapp
