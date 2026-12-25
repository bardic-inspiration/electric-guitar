// The backing band's page: pick a beat and a bassline, set tempo and key, play along.
#pragma once
#include "Widgets.h"

namespace gxapp {

class BandPage : public juce::Component {
 public:
  explicit BandPage(Processor& p);
  void refresh();                               // editor timer
  void paint(juce::Graphics&) override;

 private:
  Processor& proc_;
};

}  // namespace gxapp
