#include "Listen.h"

namespace gxapp {

ListenPage::ListenPage(Processor& p) : proc_(p) {}
void ListenPage::refresh() {}
void ListenPage::paint(juce::Graphics& g) { drawSheet(g, getLocalBounds()); }

}  // namespace gxapp
