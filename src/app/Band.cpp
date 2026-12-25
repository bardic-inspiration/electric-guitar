#include "Band.h"

namespace gxapp {

BandPage::BandPage(Processor& p) : proc_(p) {}
void BandPage::refresh() {}
void BandPage::paint(juce::Graphics& g) { drawSheet(g, getLocalBounds()); }

}  // namespace gxapp
