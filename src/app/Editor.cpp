#include "Editor.h"
#include <cmath>
#include "log.h"

namespace gxapp {

namespace {
constexpr int kPad = 14, kTop = 54, kLcdH = 152, kGap = 8, kFoot = 24;
int gEditors = 0;     // message thread only
const char* kHints = "SPACE loop   ENTER stop   R record   T tuner   M mute   TAB scene   \xe2\x86\x90 \xe2\x86\x92 patch   1-9 pick   P patches   G band   L listen   K click   . tap   D diag";
const char* kHostHints = "R record   T tuner   M mute   TAB scene   \xe2\x86\x90 \xe2\x86\x92 patch   1-9 pick   P patches   G band   L listen   K click   . tap   D diag";
}

// Everything is laid out on this fixed-size component; the editor scales it.
class Editor::Content : public juce::Component {
 public:
  explicit Content(Editor& e) : ed_(e) { setOpaque(true); }
  void paint(juce::Graphics& g) override {
    const auto& p = pal();
    g.fillAll(p.panel);
    auto top = getLocalBounds().removeFromTop(kTop).reduced(kPad + 4, 0).toFloat();
    g.setColour(p.accent);
    g.fillRoundedRectangle(juce::Rectangle<float>(9, 9).withCentre({ top.getX() + 4.5f, top.getCentreY() }), 1);
    drawText(g, "Electric Guitar", top.withTrimmedLeft(19), juce::Justification::centredLeft, p.ink, sans(15.5f, true));
    drawLabel(g, "GX-01", top.withTrimmedLeft(140), juce::Justification::centredLeft, p.ink2, 9.0f, 0.16f);
    auto foot = getLocalBounds().removeFromBottom(kFoot).reduced(kPad + 4, 0).toFloat().translated(0, -3);
    drawLabel(g, juce::String::fromUTF8(ed_.proc_.host ? kHints : kHostHints), foot, juce::Justification::centredLeft, p.ink2.withAlpha(0.85f), 8.0f, 0.06f);
    drawLabel(g, ed_.status_, foot, juce::Justification::centredRight, p.ink2, 8.0f, 0.06f);
  }
 private:
  Editor& ed_;
};

Editor::Editor(Processor& p) : juce::AudioProcessorEditor(p), proc_(p), lcd_(p), browser_(p), takes_(p), diag_(p), band_(p), listen_(p) {
  auto& set = proc_.settings();
  setDark(set.getBoolValue("dark", juce::Desktop::getInstance().isDarkModeActive()));
  look_->refresh();
  juce::LookAndFeel::setDefaultLookAndFeel(&*look_);
  gEditors++;
  setLookAndFeel(&*look_);

  content_ = std::make_unique<Content>(*this);
  addAndMakeVisible(*content_);
  content_->addAndMakeVisible(lcd_);
  lcd_.onPatchClick = [this] { showBrowser(!browser_.isVisible()); };
  for (int s = 0; s < proc_.engine.numSlots(); s++) content_->addAndMakeVisible(cards_.add(new ModuleCard(proc_, s)));
  content_->addChildComponent(browser_);
  content_->addChildComponent(takes_);
  content_->addChildComponent(diag_);
  content_->addChildComponent(band_);
  content_->addChildComponent(listen_);
  browser_.onClose = [this] { showBrowser(false); };

  for (auto* b : { &prev_, &next_, &patch_, &sceneA_, &sceneB_, &save_, &rec_, &takesBtn_, &bandBtn_, &listenBtn_, &tuner_, &mute_, &audio_, &power_, &diagBtn_, &theme_ }) content_->addAndMakeVisible(*b);
  prev_.px = next_.px = 14;
  theme_.px = 12;
  prev_.setTooltip("Previous patch  [Left]");
  next_.setTooltip("Next patch  [Right]");
  patch_.setTooltip("Browse patches  [P]");
  sceneA_.setTooltip("Scene A  [Tab]");
  sceneB_.setTooltip("Scene B: the patch's second sound  [Tab]");
  save_.setTooltip("Save what you hear as your own patch  [Ctrl+S]");
  rec_.setTooltip("Record the dry guitar and the finished sound  [R]");
  takesBtn_.setTooltip("Your recordings: play them through any patch");
  bandBtn_.setTooltip("Drums and bass to play along to  [G], play / stop  [Shift+G]");
  listenBtn_.setTooltip("Notes, chords and the key you are playing in  [L]");
  tuner_.setTooltip("Tuner  [T]");
  mute_.setTooltip("Mute the output  [M]");
  audio_.setTooltip("Audio device, sample rate and buffer size");
  power_.setTooltip("Start or stop the audio device");
  diagBtn_.setTooltip("Latency, CPU, dropouts and the log  [D]");
  theme_.setTooltip("Light or dark panel");
  power_.round = true;
  prev_.onClick = [this] { proc_.stepPatch(-1); };
  next_.onClick = [this] { proc_.stepPatch(1); };
  patch_.onClick = [this] { showBrowser(!browser_.isVisible()); };
  sceneA_.onClick = [this] { proc_.setScene(false); };
  sceneB_.onClick = [this] { proc_.setScene(true); };
  save_.onClick = [this] { savePatch(); };
  rec_.setAccent(true);
  rec_.onClick = [this] { toggleRecording(); };
  takesBtn_.onClick = [this] { showTakes(!takes_.isVisible()); };
  bandBtn_.onClick = [this] { showBand(!band_.isVisible()); };
  listenBtn_.onClick = [this] { showListen(!listen_.isVisible()); };
  tuner_.onClick = [this] { proc_.setTuner(!proc_.tuner()); };
  mute_.onClick = [this] { if (!proc_.tuner()) proc_.engine.setMute(!proc_.engine.muted()); };
  audio_.onClick = [this] { if (proc_.host) proc_.host->showAudioSettings(); };
  power_.onClick = [this] { if (proc_.host) proc_.host->setPower(!proc_.host->power()); };
  diagBtn_.onClick = [this] { showDiagnostics(!diag_.isVisible()); };
  theme_.onClick = [this] { setTheme(!isDark()); };
  audio_.setVisible(proc_.host != nullptr);
  power_.setVisible(proc_.host != nullptr);

  proc_.patchChanged.addChangeListener(this);
  setWantsKeyboardFocus(true);
  layout();
  syncPatch();

  const double scale = juce::jlimit(0.6, 2.5, set.getDoubleValue("scale", 1.0));
  setResizable(true, true);
  getConstrainer()->setFixedAspectRatio(double(kW) / double(kH));
  setResizeLimits(int(kW * 0.6), int(kH * 0.6), int(kW * 2.5), int(kH * 2.5));
  setSize(int(std::lround(kW * scale)), int(std::lround(kH * scale)));
  startTimerHz(30);
}

Editor::~Editor() {
  stopTimer();
  proc_.patchChanged.removeChangeListener(this);
  proc_.engine.setProfiling(false);
  if (proc_.tuner()) proc_.setTuner(false);
  setLookAndFeel(nullptr);
  if (--gEditors == 0) juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

void Editor::paint(juce::Graphics& g) { g.fillAll(pal().panel); }

void Editor::resized() {
  const float scale = float(getWidth()) / float(kW);
  content_->setTransform(juce::AffineTransform::scale(scale));
  content_->setBounds(0, 0, kW, kH);
  if (isShowing()) proc_.settings().setValue("scale", double(scale));
}

void Editor::layout() {
  content_->setBounds(0, 0, kW, kH);
  auto r = juce::Rectangle<int>(0, 0, kW, kH);
  auto top = r.removeFromTop(kTop).reduced(kPad, 0).withSizeKeepingCentre(kW - 2 * kPad, 26);
  // right to left: theme, diag, pwr, audio | mute, tuner | takes, rec | save, scenes | patch selector
  const auto put = [&top](Btn& b, int w, int gap = 5) { b.setBounds(top.removeFromRight(w)); top.removeFromRight(gap); };
  put(theme_, 26);
  put(diagBtn_, 48, proc_.host ? 5 : 14);
  if (proc_.host) { put(power_, 62); put(audio_, 54, 14); }
  put(mute_, 50);
  put(tuner_, 56, 14);
  put(listenBtn_, 56, 3);
  put(bandBtn_, 48, 14);
  put(takesBtn_, 50, 3);
  put(rec_, 54, 14);
  put(save_, 50, 14);
  put(sceneB_, 28, 2);
  put(sceneA_, 28, 14);
  put(next_, 26, 3);
  top.removeFromLeft(210);
  auto sel = top.removeFromRight(juce::jmin(330, top.getWidth() - 30));
  patch_.setBounds(sel);
  top.removeFromRight(3);
  prev_.setBounds(top.removeFromRight(26));

  r.removeFromBottom(kFoot);
  r = r.reduced(kPad, 0);
  lcd_.setBounds(r.removeFromTop(kLcdH));
  r.removeFromTop(kGap + 2);
  grid_ = r;
  browser_.setBounds(grid_);
  takes_.setBounds(grid_);
  diag_.setBounds(grid_);
  band_.setBounds(grid_);
  listen_.setBounds(grid_);
  // four columns; a module that asks for two takes two
  const int cols = 4, rows = 4;
  const float cw = float(grid_.getWidth() - kGap * (cols - 1)) / float(cols), ch = float(grid_.getHeight() - kGap * (rows - 1)) / float(rows);
  int col = 0, row = 0;
  for (auto* c : cards_) {
    if (c->wide() == 0) continue;               // a module with its own page instead of a card
    const int w = juce::jlimit(1, cols, c->wide());
    if (col + w > cols) { col = 0; row++; }
    c->setBounds(juce::Rectangle<float>(float(grid_.getX()) + float(col) * (cw + kGap), float(grid_.getY()) + float(row) * (ch + kGap), cw * float(w) + float(kGap * (w - 1)), ch).toNearestInt());
    col += w;
  }
}

void Editor::syncPatch() {
  const int i = proc_.patch();
  const juce::String bank = i >= 0 ? S(proc_.bank.at(i).bank) : juce::String();
  const bool roomForBank = bank.isNotEmpty() && bank.length() + proc_.patchName().length() <= 30;    // the display names it anyway
  patch_.setText((roomForBank ? bank + "  /  " : juce::String()) + proc_.patchName() + (proc_.dirty() ? " *" : "") + juce::String::fromUTF8("   \xe2\x96\xbe"));
  sceneA_.setLit(!proc_.sceneB());
  sceneB_.setLit(proc_.sceneB());
  sceneB_.setAccent(true);
  sceneB_.setDot(0);
  save_.setDot(proc_.dirty() ? 2 : 0);
  if (browser_.isVisible()) browser_.sync();
  lcd_.repaint();
}

void Editor::timerCallback() {
  tick_++;
  lcd_.refresh();
  if (!browser_.isVisible() && !takes_.isVisible() && !diag_.isVisible() && !band_.isVisible() && !listen_.isVisible())
    for (auto* c : cards_) c->refresh();
  takes_.refresh();
  diag_.refresh();
  band_.refresh();
  listen_.refresh();
  if (tick_ % 6 == 0) {
    tuner_.setLit(proc_.tuner());
    mute_.setLit(proc_.engine.muted() && !proc_.tuner());
    mute_.setAccent(true);
    const bool rec = proc_.takes.recording();
    const int s = int(proc_.takes.recordedSeconds());
    rec_.setLit(rec);
    rec_.setText(rec ? juce::String(s / 60) + ":" + juce::String(s % 60).paddedLeft('0', 2) : juce::String("Rec"));
    takesBtn_.setLit(takes_.isVisible());
    takesBtn_.setDot(proc_.takes.playing().isNotEmpty() ? 2 : 0);
    bandBtn_.setLit(band_.isVisible());
    bandBtn_.setDot(band_.playing() ? 2 : 0);
    listenBtn_.setLit(listen_.isVisible());
    diagBtn_.setLit(diag_.isVisible());
    patch_.setLit(browser_.isVisible());
    juce::String status;
    if (proc_.host) {
      const DeviceInfo d = proc_.host->device();
      power_.setDot(d.open ? 2 : 1);
      status = d.open ? d.type + "  " + d.name + "  " + juce::String(d.sampleRate / 1000.0, 1) + " kHz  " + juce::String(d.block) + " smp" + (d.xruns > 0 ? "  " + juce::String(d.xruns) + " dropouts" : juce::String())
                      : (d.error.isNotEmpty() ? d.error : juce::String("audio is off"));
    } else {
      status = juce::String(proc_.blockRate() / 1000.0, 1) + " kHz  " + juce::String(proc_.blockSize()) + " smp";
    }
    status << "   v" << GX_VERSION;
    if (status != status_) { status_ = status; content_->repaint(0, kH - kFoot, kW, kFoot); }
  }
}

void Editor::showPage(juce::Component* page) {
  for (juce::Component* c : { static_cast<juce::Component*>(&browser_), static_cast<juce::Component*>(&takes_), static_cast<juce::Component*>(&diag_),
                              static_cast<juce::Component*>(&band_), static_cast<juce::Component*>(&listen_) }) c->setVisible(c == page);
  for (auto* c : cards_) c->setVisible(page == nullptr);
  grabKeyboardFocus();
}

void Editor::showBrowser(bool on) {
  if (on) browser_.sync();
  if (on || browser_.isVisible()) showPage(on ? &browser_ : nullptr);
}
void Editor::showDiagnostics(bool on) { if (on || diag_.isVisible()) showPage(on ? &diag_ : nullptr); }
void Editor::showTakes(bool on) { if (on || takes_.isVisible()) showPage(on ? &takes_ : nullptr); }
void Editor::showBand(bool on) { if (on || band_.isVisible()) showPage(on ? &band_ : nullptr); }
void Editor::showListen(bool on) { if (on || listen_.isVisible()) showPage(on ? &listen_ : nullptr); }

void Editor::toggleRecording() {
  auto& takes = proc_.takes;
  if (takes.recording()) takes.stopRecording(); else takes.record();
  if (takes.message().isNotEmpty()) showTakes(true);         // it says what went wrong
}

void Editor::setTheme(bool dark) {
  setDark(dark);
  look_->refresh();
  proc_.settings().setValue("dark", dark);
  sendLookAndFeelChange();
  repaint();
}

void Editor::savePatch() {
  const int i = proc_.patch();
  const bool mine = i >= 0 && proc_.bank.at(i).user;
  auto* w = new juce::AlertWindow("Save patch", "Saved to the User bank, with both scenes.", juce::MessageBoxIconType::NoIcon, this);
  w->addTextEditor("name", mine ? proc_.patchName() : proc_.patchName() + " 2", "Name");
  w->addTextEditor("note", i >= 0 && mine ? S(proc_.bank.at(i).note) : juce::String(), "Note");
  w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
  w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
  juce::Component::SafePointer<Editor> self(this);
  w->enterModalState(true, juce::ModalCallbackFunction::create([self, w](int r) {
    if (!self || r != 1) return;
    juce::String name = w->getTextEditorContents("name").trim();
    if (name.isEmpty()) return;
    const int clash = self->proc_.bank.find(U(name));
    if (clash >= 0 && !self->proc_.bank.at(clash).user) name << " (mine)";    // factory names stay factory
    self->proc_.saveUserPatch(name, w->getTextEditorContents("note"));
  }), true);
}

void Editor::looper(int code) { proc_.engine.command("looper", code); }

bool Editor::keyPressed(const juce::KeyPress& k) {
  const int c = k.getKeyCode();
  const auto ch = juce::CharacterFunctions::toLowerCase(k.getTextCharacter());
  if (c == juce::KeyPress::escapeKey) {
    if (browser_.isVisible()) showBrowser(false);
    else if (takes_.isVisible()) showTakes(false);
    else if (diag_.isVisible()) showDiagnostics(false);
    else if (band_.isVisible()) showBand(false);
    else if (listen_.isVisible()) showListen(false);
    else if (proc_.tuner()) proc_.setTuner(false);
    return true;
  }
  if (k.getModifiers().isCommandDown()) {
    if (c == 'S') { savePatch(); return true; }
    return false;
  }
  if (c == juce::KeyPress::returnKey && browser_.isVisible()) { showBrowser(false); return true; }
  // Inside a host these keys belong to the host's transport; the looper has its buttons there.
  if (proc_.host) {
    if (c == juce::KeyPress::spaceKey) { looper(1); return true; }
    if (c == juce::KeyPress::returnKey) { looper(2); return true; }
    if (c == juce::KeyPress::backspaceKey || c == juce::KeyPress::deleteKey) { looper(3); return true; }
  }
  if (c == juce::KeyPress::tabKey) { proc_.setScene(!proc_.sceneB()); return true; }
  if (c == juce::KeyPress::leftKey || c == juce::KeyPress::upKey) { proc_.stepPatch(-1); return true; }
  if (c == juce::KeyPress::rightKey || c == juce::KeyPress::downKey) { proc_.stepPatch(1); return true; }
  if (ch >= '0' && ch <= '9') {
    // the nth patch of the bank on show (the browser's, or the current patch's)
    const int n = ch == '0' ? 9 : int(ch - '1');
    const int cur = proc_.patch();
    const juce::String bank = browser_.isVisible() ? browser_.bank() : (cur >= 0 ? S(proc_.bank.at(cur).bank) : juce::String());
    int seen = 0;
    for (int i = 0; i < proc_.bank.size(); i++)
      if (S(proc_.bank.at(i).bank) == bank && seen++ == n) { proc_.selectPatch(i); break; }
    return true;
  }
  switch (ch) {
    case 'r': toggleRecording(); return true;
    case 't': proc_.setTuner(!proc_.tuner()); return true;
    case 'm': if (!proc_.tuner()) proc_.engine.setMute(!proc_.engine.muted()); return true;
    case 'p': showBrowser(!browser_.isVisible()); return true;
    case 'd': showDiagnostics(!diag_.isVisible()); return true;
    case 'g': if (k.getModifiers().isShiftDown()) band_.toggle(); else showBand(!band_.isVisible()); return true;
    case 'l': showListen(!listen_.isVisible()); return true;
    case 'k': proc_.engine.command("tempo", 1); return true;
    case '.': proc_.tapTempo(); return true;
    case 'b': proc_.setScene(!proc_.sceneB()); return true;
    default: return false;
  }
}

}  // namespace gxapp
