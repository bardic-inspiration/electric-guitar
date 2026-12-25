// The standalone app: one window around the plugin, plus the sound card. On Windows it looks for
// an ASIO driver first (that is what gets the round trip under 12 ms); everywhere it remembers
// the device you chose.
//
//   "Electric Guitar" [--patch <name>] [--dark | --light] [--list-devices]
//                     [--screenshot <file.png> [--view browser|takes|diag|tuner|band|listen|listen-window] [--scene b] [--scale 2]
//                                              [--phrase song|chords|lead|riff|arp|mixed]]
//                     [--selftest]     drive every patch, key and page without a sound card; exit 0 if all is well
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

#include <cmath>
#include <cstdio>
#include <juce_audio_utils/juce_audio_utils.h>
#include "band/patterns.h"
#include "Editor.h"
#include "Processor.h"
#include "analysis.h"
#include "log.h"

extern juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace gxapp {
using gx::LogLevel;
using gx::logf;

// The native title bar stays (it brings the system's own snapping and menus) but takes the panel's
// colours where the system lets it: Windows 11, and the dark one on Windows 10.
static void tintTitleBar([[maybe_unused]] juce::Component& window) {
#if JUCE_WINDOWS
  static juce::DynamicLibrary dwm("dwmapi.dll");
  using Set = long(__stdcall*)(void*, unsigned long, const void*, unsigned long);
  const auto set = reinterpret_cast<Set>(dwm.getFunction("DwmSetWindowAttribute"));
  void* const hwnd = window.getWindowHandle();
  if (set == nullptr || hwnd == nullptr) return;
  const auto bgr = [](juce::Colour c) { return (unsigned long)(c.getRed() | c.getGreen() << 8 | c.getBlue() << 16); };
  const int dark = isDark() ? 1 : 0;
  const unsigned long bar = bgr(isDark() ? pal().bg : pal().panel), text = bgr(pal().ink);
  set(hwnd, 20, &dark, 4);      // DWMWA_USE_IMMERSIVE_DARK_MODE
  set(hwnd, 35, &bar, 4);        // DWMWA_CAPTION_COLOR
  set(hwnd, 36, &text, 4);      // DWMWA_TEXT_COLOR
#endif
}

// The audio settings, on a plate like everything else.
class AudioSheet : public juce::Component {
 public:
  explicit AudioSheet(juce::AudioDeviceManager& dm) : sel_(dm, 1, 2, 2, 2, true, false, true, false) {
    addAndMakeVisible(sel_);
    setSize(540, 460);
  }
  void paint(juce::Graphics& g) override { fillSteel(g, getLocalBounds().toFloat(), 0, pal().panel); }
  void resized() override { sel_.setBounds(getLocalBounds().reduced(10)); }
  void parentHierarchyChanged() override { if (auto* w = getTopLevelComponent(); w != this) tintTitleBar(*w); }

 private:
  juce::AudioDeviceSelectorComponent sel_;
};

class MainWindow : public juce::DocumentWindow {
 public:
  explicit MainWindow(Processor& p)
      : juce::DocumentWindow("Electric Guitar", pal().bg, juce::DocumentWindow::minimiseButton | juce::DocumentWindow::closeButton), proc_(p) {
    setUsingNativeTitleBar(true);
    editor_.reset(dynamic_cast<Editor*>(p.createEditorAndMakeActive()));
    setContentNonOwned(editor_.get(), true);
    setResizable(true, false);
    setResizeLimits(int(Editor::kW * 0.6), int(Editor::kH * 0.6), int(Editor::kW * 2.5), int(Editor::kH * 2.5));
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(Editor::kW) / double(Editor::kH));
    centreWithSize(getWidth(), getHeight());
    tintTitleBar(*this);
  }
  void lookAndFeelChanged() override { juce::DocumentWindow::lookAndFeelChanged(); if (isOnDesktop()) tintTitleBar(*this); }     // the theme was switched
  ~MainWindow() override {
    clearContentComponent();
    if (editor_) proc_.editorBeingDeleted(editor_.get());
    editor_.reset();
  }
  void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
  Editor* editor() { return editor_.get(); }

 private:
  Processor& proc_;
  std::unique_ptr<Editor> editor_;
};

class App : public juce::JUCEApplication, public StandaloneHost, private juce::ChangeListener {
 public:
  const juce::String getApplicationName() override { return "Electric Guitar"; }
  const juce::String getApplicationVersion() override { return GX_VERSION; }
  bool moreThanOneInstanceAllowed() override { return false; }

  void initialise(const juce::String&) override {
    const juce::StringArray args = getCommandLineParameterArray();
    const auto option = [&args](const char* name) { const int i = args.indexOf(name); return i >= 0 && i + 1 < args.size() ? args[i + 1] : juce::String(); };

    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    proc_.reset(dynamic_cast<Processor*>(createPluginFilter()));
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    proc_->host = this;
    auto& set = proc_->settings();

    if (args.contains("--list-devices")) { listDevices(); quit(); return; }

    juce::MemoryBlock state;
    if (state.fromBase64Encoding(set.getValue("state")) && state.getSize() > 0) proc_->setStateInformation(state.getData(), int(state.getSize()));
    if (option("--patch").isNotEmpty()) {
      const int i = proc_->bank.find(U(option("--patch")));
      if (i >= 0) proc_->selectPatch(i, option("--scene").equalsIgnoreCase("b"));
    }
    if (args.contains("--dark")) set.setValue("dark", true);
    if (args.contains("--light")) set.setValue("dark", false);

    const juce::String shot = option("--screenshot");
    // First run: as large as fits comfortably. Later runs: the size it was left at, if it still fits.
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
      const auto area = display->userBounds;
      const double fit = juce::jmin(0.9 * area.getHeight() / double(Editor::kH), 0.96 * area.getWidth() / double(Editor::kW));
      const double want = shot.isNotEmpty() ? 1.0 : set.getDoubleValue("scale", juce::jmin(fit, 1.25));
      set.setValue("scale", juce::jlimit(0.6, juce::jmax(0.6, fit), want));
    }

    const bool selfTest = args.contains("--selftest");
    player_.setProcessor(proc_.get());
    if (shot.isEmpty() && !selfTest) openDevice();
    window_ = std::make_unique<MainWindow>(*proc_);
    window_->setVisible(true);
    if (auto* e = window_->editor()) e->grabKeyboardFocus();

    if (selfTest) {
      juce::Timer::callAfterDelay(300, [this] { setApplicationReturnValue(runSelfTest()); quit(); });
      return;
    }
    if (shot.isNotEmpty()) {
      const juce::String view = option("--view");
      if (auto* e = window_->editor()) {
        if (view == "browser") e->showBrowser(true);
        if (view == "diag") e->showDiagnostics(true);
        if (view == "takes") e->showTakes(true);
        if (view == "band") e->showBand(true);
        if (view.startsWith("listen")) { e->showListen(true); e->listenPage().setOn(true, false); }
        if (view == "listen-window") e->listenPage().popOut(true);
        if (view == "tuner") proc_->setTuner(true);
      }
      playDemo(option("--phrase").isNotEmpty() ? U(option("--phrase")) : view == "tuner" ? "tuner" : view.startsWith("listen") ? "song" : "mixed", view == "band");
      const float scale = option("--scale").isNotEmpty() ? juce::jlimit(0.5f, 5.0f, option("--scale").getFloatValue()) : 2.0f;
      juce::Timer::callAfterDelay(900, [this, shot, scale] {
        if (auto* e = window_ ? window_->editor() : nullptr) {
          juce::Component* what = e->listenPage().poppedOut() ? e->listenPage().windowView() : e;
          const juce::Image img = what->createComponentSnapshot(what->getLocalBounds(), true, scale);
          juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(shot);
          out.deleteFile();
          juce::FileOutputStream os(out);
          juce::PNGImageFormat png;
          if (os.openedOk()) png.writeImageToStream(img, os);
        }
        quit();
      });
    }
  }

  void shutdown() override {
    if (proc_) {
      saveState();
      dm_.removeChangeListener(this);
      dm_.removeAudioCallback(&player_);
      dm_.removeMidiInputDeviceCallback({}, &player_);
      player_.setProcessor(nullptr);
      window_.reset();
      dm_.closeAudioDevice();
      proc_->settings().saveIfNeeded();
      proc_.reset();
    }
    gx::Log::get().close();
  }

  void systemRequestedQuit() override { quit(); }

  // ---- StandaloneHost
  DeviceInfo device() const override {
    DeviceInfo d;
    d.error = error_;
    if (auto* dev = dm_.getCurrentAudioDevice()) {
      d.open = dev->isOpen();
      d.type = dev->getTypeName();
      d.name = dev->getName();
      d.sampleRate = dev->getCurrentSampleRate();
      d.block = dev->getCurrentBufferSizeSamples();
      d.inLatency = dev->getInputLatencyInSamples();
      d.outLatency = dev->getOutputLatencyInSamples();
      d.xruns = juce::jmax(0, dev->getXRunCount());
      d.bits = dev->getCurrentBitDepth();
    }
    return d;
  }
  bool power() const override { return dm_.getCurrentAudioDevice() != nullptr; }
  void setPower(bool on) override {
    if (on) { dm_.restartLastAudioDevice(); if (!dm_.getCurrentAudioDevice()) openDevice(); }
    else dm_.closeAudioDevice();
    logf(LogLevel::Info, "audio", on ? "power on" : "power off");
  }
  void showAudioSettings() override {
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new AudioSheet(dm_));
    o.dialogTitle = "Audio";
    o.dialogBackgroundColour = pal().panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.componentToCentreAround = window_.get();
    o.launchAsync();
  }

 private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override {
    saveState();
    const DeviceInfo d = device();
    if (d.open)
      logf(LogLevel::Info, "audio", "device: %s / %s, %.0f Hz, %d samples, in %d + out %d samples of latency", d.type.toRawUTF8(), d.name.toRawUTF8(), d.sampleRate, d.block,
           d.inLatency, d.outLatency);
  }

  void saveState() {
    auto& set = proc_->settings();
    juce::MemoryBlock state;
    proc_->getStateInformation(state);
    set.setValue("state", state.toBase64Encoding());
    if (opened_)
      if (const auto xml = dm_.createStateXml()) set.setValue("audio", xml.get());
  }

  // Low-latency drivers first, and an interface before the laptop's own sound chip.
  void openDevice() {
    auto& set = proc_->settings();
    const auto saved = set.getXmlValue("audio");
    error_ = dm_.initialise(2, 2, saved.get(), true);
    if (!saved) {
      for (auto* type : dm_.getAvailableDeviceTypes()) {
        if (type->getTypeName() != "ASIO") continue;
        type->scanForDevices();
        const juce::StringArray names = type->getDeviceNames();
        if (names.isEmpty()) break;
        juce::String pick = names[0];
        for (const auto& n : names)
          if (n.containsIgnoreCase("focusrite") || n.containsIgnoreCase("scarlett")) { pick = n; break; }
        dm_.setCurrentAudioDeviceType("ASIO", true);
        auto setup = dm_.getAudioDeviceSetup();
        setup.inputDeviceName = setup.outputDeviceName = pick;
        setup.sampleRate = 48000;
        setup.bufferSize = 128;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
        const juce::String err = dm_.setAudioDeviceSetup(setup, true);
        if (err.isNotEmpty()) logf(LogLevel::Warn, "audio", "ASIO %s: %s", pick.toRawUTF8(), err.toRawUTF8());
        else error_.clear();
        break;
      }
      if (auto* dev = dm_.getCurrentAudioDevice(); dev && dev->getTypeName() != "ASIO") {
        // no ASIO: ask the shared driver for a small buffer anyway
        auto setup = dm_.getAudioDeviceSetup();
        int best = setup.bufferSize;
        for (int size : dev->getAvailableBufferSizes())
          if (size >= 128 && (size < best || best < 128)) best = size;
        if (best != setup.bufferSize) { setup.bufferSize = best; dm_.setAudioDeviceSetup(setup, true); }
      }
    }
    if (!opened_) {
      dm_.addAudioCallback(&player_);
      dm_.addMidiInputDeviceCallback({}, &player_);
      dm_.addChangeListener(this);
      opened_ = true;
    }
    for (const auto& m : juce::MidiInput::getAvailableDevices()) dm_.setMidiInputDeviceEnabled(m.identifier, true);
    if (error_.isNotEmpty()) logf(LogLevel::Warn, "audio", "no device: %s", error_.toRawUTF8());
    changeListenerCallback(nullptr);
  }

  void listDevices() {
    for (auto* type : dm_.getAvailableDeviceTypes()) {
      type->scanForDevices();
      std::printf("%s\n", type->getTypeName().toRawUTF8());
      for (const auto& n : type->getDeviceNames(true)) std::printf("  in   %s\n", n.toRawUTF8());
      for (const auto& n : type->getDeviceNames(false)) std::printf("  out  %s\n", n.toRawUTF8());
    }
  }

  // Everything a player can reach, without a player: each patch and scene through the audio path,
  // every page painted, every shortcut pressed, a patch saved and deleted, the state round-tripped.
  int runSelfTest() {
    int bad = 0;
    const auto check = [&bad](bool ok, const char* what) { if (!ok) { bad++; std::printf("FAIL %s\n", what); } };
    auto* e = window_->editor();
    const double sr = 48000;
    const int block = 96;
    proc_->prepareToPlay(sr, block);
    const gx::Audio in = gx::phrase("riff", sr, 2.0);
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    size_t pos = 0;
    const auto run = [&](int blocks) {
      bool finite = true;
      float peak = 0;
      for (int b = 0; b < blocks; b++) {
        if (pos + size_t(block) > in.l.size()) pos = 0;
        buf.copyFrom(0, 0, in.l.data() + pos, block);
        buf.copyFrom(1, 0, in.l.data() + pos, block);
        pos += size_t(block);
        proc_->processBlock(buf, midi);
        for (int c = 0; c < 2; c++)
          for (int i = 0; i < block; i++) { const float v = buf.getSample(c, i); finite = finite && std::isfinite(v); peak = juce::jmax(peak, std::abs(v)); }
      }
      return finite && peak <= 1.0f;
    };
    const auto paint = [e] { return e->createComponentSnapshot(e->getLocalBounds(), true, 1.0f).isValid(); };

    for (int i = 0; i < proc_->bank.size(); i++) {
      proc_->selectPatch(i);
      check(run(30), "patch output (A)");
      proc_->setScene(true);
      check(run(20), "patch output (B)");
    }
    check(paint(), "paint panel");
    e->showBrowser(true);  check(paint(), "paint browser");
    e->showDiagnostics(true); run(10); check(paint(), "paint diagnostics");
    e->showDiagnostics(false);
    for (const char key : { 't', 't', 'm', 'm', 'p', 'p', 'd', 'd', 'g', 'g', 'l', 'l', 'k', 'k', '.', '.', 'b', '3', '0' }) check(e->keyPressed(juce::KeyPress(key, 0, juce::juce_wchar(key))), "key");
    for (const int key : { juce::KeyPress::spaceKey, juce::KeyPress::spaceKey, juce::KeyPress::returnKey, juce::KeyPress::backspaceKey, juce::KeyPress::tabKey,
                           juce::KeyPress::leftKey, juce::KeyPress::rightKey, juce::KeyPress::escapeKey }) {
      check(e->keyPressed(juce::KeyPress(key)), "key");
      check(run(8), "output after key");
    }
    proc_->setTuner(true);  run(40); check(paint(), "paint tuner");
    proc_->setTuner(false);

    // listening: names what is played, in the panel and in its own window, and costs nothing when off
    {
      auto& page = e->listenPage();
      auto& tap = proc_->engine.listenTap();
      const bool was = page.on();
      page.setOn(false, false);
      run(50);
      check(!tap.listening() && tap.waiting() == 0, "nothing is listened to when off");
      page.setOn(true, false);
      juce::Thread::sleep(50);                                 // its thread starts with an empty ring
      playDemo("song");
      for (int k = 0; k < 200 && tap.waiting() > 0; k++) juce::Thread::sleep(5);
      juce::Thread::sleep(50);
      page.refresh();
      check(page.heard().key == gx::Key{ 7, false }, "the key is heard");
      check(page.heard().loop.size() == 4 && page.heard().loops == 3, "the progression is heard");
      e->showListen(true);
      check(paint(), "paint listen");
      page.popOut(true);
      auto* view = page.windowView();
      check(view != nullptr && !page.isVisible() && view->createComponentSnapshot(view->getLocalBounds()).isValid(), "listen in a window");
      if (view != nullptr) check(view->getTopLevelComponent()->keyPressed(juce::KeyPress('l', 0, 'l')) && page.isVisible(), "the panel's keys work in the window");
      e->showListen(false);
      const float key = proc_->value("band.key"), scale = proc_->value("band.scale");
      page.onUseKey(5, false);
      check(proc_->value("band.key") == 5 && proc_->value("band.scale") == 0, "the key found sets the band");
      proc_->setValue("band.key", key);
      proc_->setValue("band.scale", scale);
      page.popOut(false);
      check(page.windowView() == nullptr, "the window closes");
      page.setOn(was, false);
      proc_->prepareToPlay(sr, block);
    }

    // a take: record a riff, list it, play it back into a silent input, note, delete
    {
      auto& takes = proc_->takes;
      const juce::File real = takes.folder(), temp = juce::File::createTempFile("takes");
      takes.setFolder(temp);
      proc_->selectPatch(proc_->bank.find("12:51"));          // not a name a file may have
      proc_->setValue("in.gain", 6.0f);
      run(20);
      const auto ready = proc_->host;
      proc_->host = nullptr;                                  // there is no sound card to be switched on
      check(e->keyPressed(juce::KeyPress('r', 0, 'r')) && takes.recording(), "start recording");
      run(500);
      proc_->setScene(true);
      takes.poll();
      run(100);
      check(e->keyPressed(juce::KeyPress('r', 0, 'r')) && !takes.recording(), "stop recording");
      check(takes.list().size() == 1 && takes.message().isEmpty(), "the take is listed");
      if (takes.list().size() == 1) {
        const Take t = takes.list()[0];
        check(std::abs(t.seconds - 600.0 * block / sr) < 1e-6 && t.dry.existsAsFile() && t.wet.existsAsFile() && !t.clipped && !t.gaps, "the take is complete");
        const juce::var meta = juce::JSON::parse(t.meta);
        check(meta["patch"].toString().startsWith("12:51") && meta["changes"].size() == 1 && std::abs(double(meta["settings"]["in.gain"]) - 6.0) < 1e-3, "the take says how it was made");
        takes.setNote(0, "bridge pickup");
        takes.rescan();
        check(takes.list()[0].note == "bridge pickup", "the note is kept");
        proc_->setValue("in.gain", -3.0f);                    // the trim must not be applied to a take twice
        run(20);
        proc_->engine.module(proc_->engine.slotIndex("in")).meter[0].store(0);
        check(takes.play(0), "play the take");
        for (int b = 0; b < 700; b++) {
          buf.clear();
          proc_->processBlock(buf, midi);
        }
        const float back = juce::Decibels::gainToDecibels(proc_->engine.module(proc_->engine.slotIndex("in")).meter[0].load());
        check(std::abs(back - t.peakDb) < 0.2f, "the take plays at its own level");
        e->showTakes(true);
        check(paint(), "paint takes");
        e->showTakes(false);
        takes.stopPlaying();
        for (const auto& f : { t.dry, t.wet, t.meta }) f.deleteFile();   // not to the bin: nobody wants these back
        takes.rescan();
        check(takes.list().empty(), "the take is gone");
      }
      proc_->host = ready;
      proc_->setValue("in.gain", 0.0f);
      temp.deleteRecursively();
      takes.setFolder(real);
    }

    // the band: play it, change patch and beat under it, stop
    {
      const int band = proc_->engine.slotIndex("band");
      const auto state = [&] { return int(proc_->engine.module(band).meter[0].load()); };
      const juce::KeyPress playKey('g', juce::ModifierKeys::shiftModifier, 'G');
      e->showBand(true);
      check(e->keyPressed(playKey), "band key");
      check(run(1500) && state() == 2, "the band plays after the count-in");
      proc_->setValue("band.beat", 5.0f);
      proc_->selectPatch(3);
      check(run(1500) && state() == 2 && proc_->value("band.beat") == 5.0f, "the band plays on through a patch change");
      check(paint(), "paint band");
      const auto tempoAfter = [&](int style, float byHand) {     // the tempo past the bar line after picking a style
        proc_->setValue("tempo.bpm", 100.0f);
        run(20);
        e->bandPage().pickStyle(style);
        if (byHand > 0) proc_->setValue("tempo.bpm", byHand);
        for (int k = 0; k < 60; k++) { run(30); e->bandPage().refresh(); }
        return proc_->value("tempo.bpm");
      };
      const int last = int(gx::band::styles().size()) - 1;
      check(std::abs(tempoAfter(last, 0) - gx::band::styles()[size_t(last)].bpm) < 0.1f, "a style brings its tempo");
      check(std::abs(tempoAfter(0, 97) - 97) < 0.1f, "a tempo set by hand after picking a style stands");
      proc_->setValue("band.beat", 5.0f);
      juce::MemoryBlock kept;
      proc_->getStateInformation(kept);
      proc_->setValue("band.beat", 0.0f);
      proc_->setStateInformation(kept.getData(), int(kept.getSize()));
      check(proc_->value("band.beat") == 5.0f, "the band's settings are saved with the state");
      check(e->keyPressed(playKey), "band key");
      check(run(100) && state() == 0, "the band stops");
      e->showBand(false);
    }

    // a user patch: save, find, reload from disk in a second bank, delete
    proc_->selectPatch(proc_->bank.find("Lady Writer"));
    proc_->setValue("amp.gain", 0.77f);
    const int saved = proc_->saveUserPatch("Self Test", "made by --selftest");
    check(saved >= 0 && proc_->bank.at(saved).user, "save user patch");
    proc_->selectPatch(0);
    proc_->selectPatch(proc_->bank.find("Self Test"));
    check(std::abs(proc_->value("amp.gain") - 0.77f) < 1e-3f, "user patch recalls its values");
    juce::MemoryBlock state;
    proc_->getStateInformation(state);
    proc_->selectPatch(0);
    proc_->setStateInformation(state.getData(), int(state.getSize()));
    check(proc_->patchName() == "Self Test" && std::abs(proc_->value("amp.gain") - 0.77f) < 1e-3f, "state round trip");
    check(proc_->deleteUserPatch(proc_->bank.find("Self Test")), "delete user patch");
    check(proc_->bank.find("Self Test") < 0, "user patch is gone");
    check(run(20) && paint(), "still running at the end");
    check(proc_->engine.perf().faults.load() == 0, "no audio faults");
    std::printf("selftest: %d patches, %s\n", proc_->bank.size(), bad ? "FAILED" : "ok");
    return bad ? 1 : 0;
  }

  // For screenshots: run a few seconds of the test phrase through the rig so the scope, the
  // meters and the tuner have something to show.
  void playDemo(const std::string& what, bool withBand = false) {
    const double sr = 48000;
    const int block = 128;
    proc_->prepareToPlay(sr, block);
    if (withBand) proc_->engine.command("band", 2);
    const bool heard = proc_->engine.listenTap().listening();
    gx::Audio in = gx::phrase(what, sr, heard ? 26.4 : 3.2);
    if (what == "tuner") in.l = gx::sine(110.4, 2.0, sr, 0.2f);     // an A string, a touch sharp
    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;
    for (size_t pos = 0; pos + size_t(block) <= in.l.size(); pos += size_t(block)) {
      buf.copyFrom(0, 0, in.l.data() + pos, block);
      buf.copyFrom(1, 0, in.l.data() + pos, block);
      proc_->processBlock(buf, midi);
      // much faster than life: let the listener keep up
      for (int k = 0; heard && proc_->engine.listenTap().waiting() > 16384 && k < 500; k++) juce::Thread::sleep(1);
    }
  }

  std::unique_ptr<Processor> proc_;
  juce::AudioDeviceManager dm_;
  juce::AudioProcessorPlayer player_;
  std::unique_ptr<MainWindow> window_;
  juce::String error_;
  bool opened_ = false;
};

}  // namespace gxapp

juce::JUCEApplicationBase* juce_CreateApplication() { return new gxapp::App(); }

#endif
