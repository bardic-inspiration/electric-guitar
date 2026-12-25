#include "Editor.h"
#include <cmath>
#include <iterator>
#include "log.h"

namespace gxapp {

namespace {
// The faceplate holds the toolbar and the display's window; below it every module is a plate of its
// own, and only a seam lies between them.
constexpr int kPad = 8, kSeam = 3, kBar = 44, kLcdH = 172, kFace = kBar + kLcdH + 8, kFoot = 22;
int gEditors = 0;     // message thread only
// key, what it does; the first two are the standalone app's
const char* kKeys[][2] = { { "Space", "loop" }, { "Enter", "stop" }, { "Tab", "scene" }, { "\xe2\x86\x90 \xe2\x86\x92", "patch" }, { "1-9", "pick" }, { "P", "patches" }, { "G", "band" }, { "Shift+G", "play it" }, { "L", "listen" },
                           { "R", "record" }, { "T", "tuner" }, { "M", "mute" }, { "K", "click" }, { ".", "tap" }, { "D", "diag" } };
}

// Everything is laid out on this fixed-size component; the editor scales it.
class Editor::Content : public juce::Component {
 public:
  explicit Content(Editor& e) : ed_(e) { setOpaque(true); }
  void paint(juce::Graphics& g) override {
    const auto& p = pal();
    g.fillAll(p.bg);
    const auto face = getLocalBounds().reduced(kPad, 0).withY(kPad).withHeight(kFace).toFloat();
    if (touches(g, face)) drawPlate(g, face, p.panel);
    const auto bar = face.withHeight(kBar);
    if (touches(g, bar)) {
      drawText(g, "Electric Guitar", bar.withTrimmedLeft(12), juce::Justification::centredLeft, p.ink, sans(16, true));
      for (int x : ed_.seams_) drawSeam(g, juce::Rectangle<float>(2, float(kBar) - 18).withCentre({ float(x), bar.getCentreY() }));
    }
    auto foot = getLocalBounds().removeFromBottom(kFoot).reduced(kPad + 4, 0).toFloat();
    if (!touches(g, foot)) return;
    const juce::Colour ink = isDark() ? p.ink2 : p.key, bright = isDark() ? p.ink : juce::Colours::white;
    drawText(g, ed_.status_, foot.withTrimmedRight(12), juce::Justification::centredRight, ink, mono(10));
    const juce::Font key = mono(10, true), word = mono(10);
    for (size_t i = ed_.proc_.host ? 0 : 2; i < std::size(kKeys); i++) {
      const juce::String k = juce::String::fromUTF8(kKeys[i][0]), w = kKeys[i][1];
      drawText(g, k, foot, juce::Justification::centredLeft, bright, key);
      foot.removeFromLeft(juce::GlyphArrangement::getStringWidth(key, k) + 4);
      drawText(g, w, foot, juce::Justification::centredLeft, ink, word);
      foot.removeFromLeft(juce::GlyphArrangement::getStringWidth(word, w) + 11);
    }
  }
 private:
  Editor& ed_;
};

Editor::Editor(Processor& p) : juce::AudioProcessorEditor(p), proc_(p), lcd_(p), browser_(p), takes_(p), diag_(p), band_(p), listen_(p) {
  auto& set = proc_.settings();
  setDark(set.getBoolValue("dark", true));             // midnight unless you say otherwise
  look_->refresh();
  juce::LookAndFeel::setDefaultLookAndFeel(&*look_);
  gEditors++;
  setLookAndFeel(&*look_);

  content_ = std::make_unique<Content>(*this);
  addAndMakeVisible(*content_);
  content_->addAndMakeVisible(lcd_);
  lcd_.onPatchClick = [this] { showBrowser(!browser_.isVisible()); };
  lcd_.onPage = [this](const std::string& id) { if (id == "band") showBand(!band_.isVisible()); };
  for (int s = 0; s < proc_.engine.numSlots(); s++) content_->addAndMakeVisible(cards_.add(new ModuleCard(proc_, s)));
  content_->addChildComponent(browser_);
  content_->addChildComponent(takes_);
  content_->addChildComponent(diag_);
  content_->addChildComponent(band_);
  content_->addChildComponent(listen_);
  browser_.onClose = [this] { showBrowser(false); };

  for (auto* b : { &prev_, &next_, &patch_, &sceneA_, &sceneB_, &save_, &rec_, &takesBtn_, &bandBtn_, &listenBtn_, &tuner_, &mute_, &audio_, &power_, &diagBtn_, &theme_ }) content_->addAndMakeVisible(*b);
  const auto turn = [](int quarter) { return [quarter](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { drawChevron(g, r.getCentre(), 4, c, quarter); }; };
  prev_.icon = turn(1);
  next_.icon = turn(3);
  theme_.icon = [](juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const auto o = juce::Rectangle<float>(12, 12).withCentre(r.getCentre());
    juce::Path half;
    half.addPieSegment(o, 0, juce::MathConstants<float>::pi, 0);
    g.setColour(c);
    g.fillPath(half);
    g.drawEllipse(o.reduced(0.6f), 1.2f);
  };
  for (auto* b : { &prev_, &patch_, &sceneA_, &bandBtn_, &rec_, &tuner_, &audio_, &power_, &diagBtn_ }) b->joinR = true;
  for (auto* b : { &patch_, &next_, &sceneB_, &listenBtn_, &takesBtn_, &mute_, &power_, &diagBtn_, &theme_ }) b->joinL = true;
  if (!proc_.host) diagBtn_.joinL = false;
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
  prev_.onClick = [this] { proc_.stepPatch(-1); };
  next_.onClick = [this] { proc_.stepPatch(1); };
  patch_.onClick = [this] { showBrowser(!browser_.isVisible()); };
  sceneA_.onClick = [this] { proc_.setScene(false); };
  sceneB_.onClick = [this] { proc_.setScene(true); };
  save_.onClick = [this] { savePatch(); };
  sceneA_.setAccent(true);
  sceneB_.setAccent(true);
  rec_.setAlert(true);
  mute_.setAlert(true);
  rec_.onClick = [this] { toggleRecording(); };
  takesBtn_.onClick = [this] { showTakes(!takes_.isVisible()); };
  listen_.onUseKey = [this](int tonic, bool minor) { band_.useKey(tonic, minor); };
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

void Editor::paint(juce::Graphics& g) { g.fillAll(pal().bg); }

void Editor::resized() {
  const float scale = float(getWidth()) / float(kW);
  content_->setTransform(juce::AffineTransform::scale(scale));
  content_->setBounds(0, 0, kW, kH);
  if (isShowing()) proc_.settings().setValue("scale", double(scale));
}

void Editor::layout() {
  content_->setBounds(0, 0, kW, kH);
  auto r = juce::Rectangle<int>(0, 0, kW, kH).reduced(kPad, 0).withTrimmedTop(kPad);
  auto face = r.removeFromTop(kFace);
  auto top = face.removeFromTop(kBar).reduced(kPad, 0).withSizeKeepingCentre(kW - 4 * kPad, 26);
  lcd_.setBounds(face.removeFromTop(kLcdH).reduced(kPad, 0));
  // four groups, a seam between each: patch and scene | playing along | recording | the rest.
  // From the right; the patch name gets what is left.
  seams_.clear();
  const auto put = [&top](Btn& b, int w) { b.setBounds(top.removeFromRight(w)); };
  const auto seam = [&] { top.removeFromRight(12); seams_.push_back(top.getRight()); top.removeFromRight(12); };
  put(theme_, 28);
  put(diagBtn_, 44);
  if (proc_.host) { put(power_, 50); put(audio_, 50); }
  top.removeFromRight(6);
  put(mute_, 48);
  put(tuner_, 50);
  seam();
  put(takesBtn_, 50);
  put(rec_, 50);
  seam();
  put(listenBtn_, 54);
  put(bandBtn_, 50);
  seam();
  put(save_, 50);
  top.removeFromRight(6);
  put(sceneB_, 28);
  put(sceneA_, 28);
  top.removeFromRight(6);
  top.removeFromLeft(126);
  put(next_, 26);
  prev_.setBounds(top.removeFromLeft(26));
  patch_.setBounds(top);

  r.removeFromBottom(kFoot);
  r.removeFromTop(kSeam);
  grid_ = r;
  browser_.setBounds(grid_);
  takes_.setBounds(grid_);
  diag_.setBounds(grid_);
  band_.setBounds(grid_);
  listen_.setBounds(grid_);
  // four columns; a module that asks for two takes two
  const int cols = 4, rows = 4;
  const float cw = float(grid_.getWidth() - kSeam * (cols - 1)) / float(cols), ch = float(grid_.getHeight() - kSeam * (rows - 1)) / float(rows);
  int col = 0, row = 0;
  for (auto* c : cards_) {
    if (c->wide() == 0) continue;               // a module with its own page instead of a card
    const int w = juce::jlimit(1, cols, c->wide());
    if (col + w > cols) { col = 0; row++; }
    c->setBounds(juce::Rectangle<float>(float(grid_.getX()) + float(col) * (cw + kSeam), float(grid_.getY()) + float(row) * (ch + kSeam), cw * float(w) + float(kSeam * (w - 1)), ch).toNearestInt());
    col += w;
  }
}

void Editor::syncPatch() {
  const int i = proc_.patch();
  const juce::String bank = i >= 0 ? S(proc_.bank.at(i).bank) : juce::String();
  const bool roomForBank = bank.isNotEmpty() && bank.length() + proc_.patchName().length() <= 44;    // the display names it anyway
  patch_.setText((roomForBank ? bank + "  /  " : juce::String()) + proc_.patchName() + (proc_.dirty() ? " *" : "") + juce::String::fromUTF8("   \xe2\x96\xbe"));
  sceneA_.setLit(!proc_.sceneB());
  sceneB_.setLit(proc_.sceneB());
  save_.setDot(proc_.dirty() ? 2 : 0);
  if (browser_.isVisible()) browser_.sync();
  lcd_.sync();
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
    const bool rec = proc_.takes.recording();
    const int s = int(proc_.takes.recordedSeconds());
    rec_.setLit(rec);
    rec_.setText(rec ? juce::String(s / 60) + ":" + juce::String(s % 60).paddedLeft('0', 2) : juce::String("Rec"));
    takesBtn_.setLit(takes_.isVisible());
    takesBtn_.setDot(proc_.takes.playing().isNotEmpty() ? 2 : 0);
    bandBtn_.setLit(band_.isVisible());
    bandBtn_.setDot(band_.playing() ? 2 : 0);
    listenBtn_.setLit(listen_.isVisible());
    listenBtn_.setDot(listen_.on() ? 2 : 0);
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
  auto& desktop = juce::Desktop::getInstance();              // every open window, not only this one
  for (int i = desktop.getNumComponents(); --i >= 0;) desktop.getComponent(i)->sendLookAndFeelChange();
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
