#include "Processor.h"
#include <algorithm>
#include <cmath>
#include "Editor.h"
#include "log.h"

namespace gxapp {
using gx::LogLevel;
using gx::logf;

namespace {
juce::String hostId(const std::string& id) { return S(id).replaceCharacter('.', '_'); }
constexpr int kMaxChunk = 4096;
}  // namespace

juce::File Processor::dataDir() {
  return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("GX").getChildFile("Electric Guitar");
}

juce::PropertiesFile& Processor::settings() {
  if (!settings_) {
    juce::PropertiesFile::Options o;
    o.applicationName = "Electric Guitar";
    o.filenameSuffix = ".xml";
    o.millisecondsBeforeSaving = 1500;
    dataDir().createDirectory();
    settings_ = std::make_unique<juce::PropertiesFile>(dataDir().getChildFile("settings.xml"), o);
  }
  return *settings_;
}

juce::AudioProcessorValueTreeState::ParameterLayout Processor::layout() {
  juce::AudioProcessorValueTreeState::ParameterLayout out;
  for (int i = 0; i < engine.numParams(); i++) {
    const auto& ref = engine.param(i);
    const gx::ModuleInfo& mod = *engine.slot(ref.slot).info;
    const juce::ParameterID pid{ hostId(ref.id), 1 };
    if (!ref.def) {
      out.add(std::make_unique<juce::AudioParameterBool>(pid, S(mod.name) + " On", ref.defaultValue > 0.5f));
      continue;
    }
    const gx::ParamDef def = *ref.def;       // by value: the lambdas below outlive nothing, but stay self-contained
    const juce::String name = S(mod.name) + " " + S(def.label);
    if (def.isChoice()) {
      juce::StringArray opts;
      for (const auto& o : def.opts) opts.add(S(o));
      out.add(std::make_unique<juce::AudioParameterChoice>(pid, name, opts, int(std::lround(def.def))));
      continue;
    }
    juce::NormalisableRange<float> range(
        def.min, def.max,
        [def](float, float, float n) { return gx::fromNorm(def, n); },
        [def](float, float, float v) { return gx::toNorm(def, v); },
        [def](float, float, float v) { return gx::fit(def, v); });
    out.add(std::make_unique<juce::AudioParameterFloat>(
        pid, name, range, def.def,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([def](float v, int) { return S(gx::show(def, v)); })
            .withValueFromStringFunction([def](const juce::String& t) {
              return gx::fit(def, t.replace(juce::String::fromUTF8("\xe2\x88\x92"), "-").retainCharacters("-0123456789.").getFloatValue());
            })));
  }
  return out;
}

Processor::Processor()
    : juce::AudioProcessor(BusesProperties()
                               .withInput("Input", juce::AudioChannelSet::stereo(), true)
                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      bank(engine),
      apvts(*this, nullptr, "GX", layout()) {
  static std::atomic<bool> logOpen{ false };
  if (!logOpen.exchange(true)) {
    const juce::File logs = dataDir().getChildFile("logs");
    logs.createDirectory();
    gx::Log::get().open(U(logs.getFullPathName()));
    logf(LogLevel::Info, "app", "Electric Guitar %s, JUCE %d.%d.%d, %s", GX_VERSION, JUCE_MAJOR_VERSION, JUCE_MINOR_VERSION, JUCE_BUILDNUMBER,
         juce::SystemStats::getOperatingSystemName().toRawUTF8());
  }
  for (int i = 0; i < engine.numParams(); i++) {
    const juce::String id = hostId(engine.param(i).id);
    params_.push_back(apvts.getParameter(id));
    raw_.push_back(apvts.getRawParameterValue(id));
    jassert(params_.back() && raw_.back());
  }
  looper_ = engine.slotIndex("looper");
  band_ = engine.slotIndex("band");
  trim_ = engine.paramIndex("in.gain");
  std::string err;
  if (!bank.loadFactory(&err)) logf(LogLevel::Error, "patches", "factory bank: %s", err.c_str());
  loadUserPatches();
  scratch_.setSize(2, kMaxChunk);
  if (bank.size() > 0) selectPatch(juce::jmax(0, bank.find("Glass")));
  startTimerHz(20);
}

Processor::~Processor() {
  stopTimer();
  takes.stopRecording();         // while the engine and the patch are still there
}

bool Processor::isBusesLayoutSupported(const BusesLayout& l) const {
  const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
  return out == juce::AudioChannelSet::stereo() && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void Processor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  rate_ = sampleRate;
  block_ = samplesPerBlock;
  for (int i = 0; i < engine.numParams(); i++) engine.set(i, value(i));
  engine.prepare(sampleRate);
  seenLatency_ = engine.latencySamples();
  setLatencySamples(seenLatency_);
  logf(LogLevel::Info, "audio", "prepare: %.0f Hz, %d samples (%.2f ms per block)", sampleRate, samplesPerBlock, 1000.0 * samplesPerBlock / sampleRate);
}

void Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  for (int i = 0; i < engine.numParams(); i++) engine.set(i, raw_[size_t(i)]->load(std::memory_order_relaxed));

  // Program changes pick patches; CC 64 (a footswitch) picks the scene; CC 80 / 81 work the looper, CC 82 the band.
  for (const auto meta : midi) {
    const auto m = meta.getMessage();
    if (m.isProgramChange()) midiProgram_.store(m.getProgramChangeNumber());
    else if (m.isController()) {
      const int cc = m.getControllerNumber(), v = m.getControllerValue();
      if (cc == 64) midiScene_.store(v >= 64 ? 1 : 0);
      else if (cc == 80 && v >= 64 && looper_ >= 0) engine.module(looper_).command(1, 0);
      else if (cc == 81 && v >= 64 && looper_ >= 0) engine.module(looper_).command(2, 0);
      else if (cc == 82 && v >= 64) engine.module(band_).command(1, 0);
    }
  }
  midi.clear();

  float bpm = 0;
  if (auto* head = getPlayHead())
    if (const auto pos = head->getPosition())
      if (const auto b = pos->getBpm()) bpm = float(*b);
  engine.setHostBpm(wrapperType == wrapperType_Standalone ? 0.0f : bpm);

  const int numIn = juce::jmin(2, getTotalNumInputChannels()), numOut = juce::jmin(2, getTotalNumOutputChannels());
  const int n = buffer.getNumSamples();
  if (numOut < 1 || n == 0) return;
  for (int pos = 0; pos < n; pos += kMaxChunk) {
    const int k = juce::jmin(kMaxChunk, n - pos);
    const float* in[2] = { scratch_.getReadPointer(0), scratch_.getReadPointer(1) };
    for (int c = 0; c < 2; c++) {
      if (c < numIn) scratch_.copyFrom(c, 0, buffer, c, pos, k);
      else if (numIn > 0) scratch_.copyFrom(c, 0, scratch_, 0, 0, k);
      else scratch_.clear(c, 0, k);
    }
    takes.fillInput(scratch_.getWritePointer(0), scratch_.getWritePointer(1), k, value(trim_));
    float* out[2] = { buffer.getWritePointer(0) + pos, numOut > 1 ? buffer.getWritePointer(1) + pos : scratch_.getWritePointer(1) };
    // with a single output channel the right side goes to scratch (it is read before it is written)
    engine.process(in, juce::jmax(1, numIn), out, 2, k);
  }
  for (int c = 2; c < buffer.getNumChannels(); c++) buffer.clear(c, 0, n);
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }

// ------------------------------------------------------------------------------------ parameters

void Processor::setValue(int i, float v) {
  auto* p = params_[size_t(i)];
  const float n = p->convertTo0to1(v);
  if (std::abs(n - p->getValue()) > 1e-7f) p->setValueNotifyingHost(n);
}

std::vector<float> Processor::moduleValues(int slot) const {
  const auto& s = engine.slot(slot);
  std::vector<float> v(s.info->params.size());
  for (size_t k = 0; k < v.size(); k++) v[k] = value(s.p0 + int(k));
  return v;
}

// --------------------------------------------------------------------------------------- patches

void Processor::applyValues(const std::vector<float>& v) {
  const auto& ctl = bank.controlled();
  for (size_t k = 0; k < ctl.size() && k < v.size(); k++) setValue(ctl[k], v[k]);
  applied_ = v;
  dirty_ = false;
}

void Processor::selectPatch(int index, bool b) {
  if (bank.size() == 0) return;
  patch_ = juce::jlimit(0, bank.size() - 1, index);
  scene_[0] = bank.values(patch_, false);
  scene_[1] = bank.values(patch_, true);
  sceneB_ = b;
  applyValues(scene_[b ? 1 : 0]);
  logf(LogLevel::Info, "patch", "%s / %s%s", bank.at(patch_).bank.c_str(), bank.at(patch_).name.c_str(), b ? " (B)" : "");
  updateHostDisplay(juce::AudioProcessor::ChangeDetails().withProgramChanged(true));
  patchChanged.sendChangeMessage();
}

void Processor::stepPatch(int delta) {
  if (bank.size() > 0) selectPatch((juce::jmax(0, patch_) + delta + bank.size()) % bank.size());
}

void Processor::setScene(bool b) {
  if (b == sceneB_ || patch_ < 0) return;
  std::vector<float> now(bank.controlled().size());
  for (size_t k = 0; k < now.size(); k++) now[k] = value(bank.controlled()[k]);
  scene_[sceneB_ ? 1 : 0] = now;                 // edits to a scene survive a visit to the other
  const bool wasDirty = dirty_;
  sceneB_ = b;
  applyValues(scene_[b ? 1 : 0]);
  dirty_ = wasDirty;
  patchChanged.sendChangeMessage();
}

int Processor::saveUserPatch(const juce::String& name, const juce::String& note) {
  std::vector<float> now(bank.controlled().size());
  for (size_t k = 0; k < now.size(); k++) now[k] = value(bank.controlled()[k]);
  scene_[sceneB_ ? 1 : 0] = now;
  const bool same = scene_[0] == scene_[1];
  const int i = bank.putUser(U(name.trim()), U(note.trim()), scene_[0], same ? std::vector<float>{} : scene_[1]);
  storeUserPatches();
  patch_ = i;
  applied_ = now;
  dirty_ = false;
  logf(LogLevel::Info, "patch", "saved \"%s\"", name.toRawUTF8());
  updateHostDisplay(juce::AudioProcessor::ChangeDetails().withProgramChanged(true));
  patchChanged.sendChangeMessage();
  return i;
}

bool Processor::deleteUserPatch(int index) {
  const juce::String current = patchName();
  if (!bank.removeUser(index)) return false;
  storeUserPatches();
  patch_ = bank.find(U(current));
  if (patch_ < 0) selectPatch(juce::jmin(index, bank.size() - 1));
  patchChanged.sendChangeMessage();
  return true;
}

void Processor::loadUserPatches() {
  const juce::File f = dataDir().getChildFile("patches.json");
  if (!f.existsAsFile()) return;
  std::string err;
  if (!bank.addJson(U(f.loadFileAsString()), true, &err)) logf(LogLevel::Warn, "patches", "user patches: %s", err.c_str());
}

void Processor::storeUserPatches() {
  const juce::File f = dataDir().getChildFile("patches.json");
  f.getParentDirectory().createDirectory();
  if (!f.replaceWithText(S(bank.userJson()))) logf(LogLevel::Error, "patches", "cannot write %s", f.getFullPathName().toRawUTF8());
}

// ----------------------------------------------------------------------------------------- state

void Processor::getStateInformation(juce::MemoryBlock& dest) {
  auto state = apvts.copyState();
  state.setProperty("patch", patchName(), nullptr);
  state.setProperty("scene", sceneB_ ? 1 : 0, nullptr);
  juce::StringArray other;
  for (float v : scene_[sceneB_ ? 0 : 1]) other.add(juce::String(v, 5));
  state.setProperty("otherScene", other.joinIntoString(" "), nullptr);
  if (auto xml = state.createXml()) copyXmlToBinary(*xml, dest);
}

void Processor::setStateInformation(const void* data, int size) {
  const auto xml = getXmlFromBinary(data, size);
  if (!xml || !xml->hasTagName(apvts.state.getType())) return;
  const auto state = juce::ValueTree::fromXml(*xml);
  apvts.replaceState(state);
  // A host may have left a switch or a choice between two positions; the state holds the real one.
  for (int k = 0; k < engine.numParams(); k++) setValue(k, value(k));
  const int i = bank.find(U(state.getProperty("patch").toString()));
  if (i >= 0) {
    patch_ = i;
    sceneB_ = int(state.getProperty("scene", 0)) != 0;
    scene_[0] = bank.values(i, false);
    scene_[1] = bank.values(i, true);
    std::vector<float> now(bank.controlled().size());
    for (size_t k = 0; k < now.size(); k++) now[k] = value(bank.controlled()[k]);
    applied_ = scene_[sceneB_ ? 1 : 0];
    scene_[sceneB_ ? 1 : 0] = now;
    juce::StringArray other;
    other.addTokens(state.getProperty("otherScene").toString(), " ", "");
    other.removeEmptyStrings();
    if (size_t(other.size()) == now.size())
      for (size_t k = 0; k < now.size(); k++) scene_[sceneB_ ? 0 : 1][k] = other[int(k)].getFloatValue();
  }
  patchChanged.sendChangeMessage();
}

// ----------------------------------------------------------------------------------------- panel

void Processor::tapTempo() {
  const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
  if (!taps_.empty() && now - taps_.back() > 2.5) taps_.clear();
  taps_.push_back(now);
  if (taps_.size() > 6) taps_.erase(taps_.begin());
  if (taps_.size() >= 2) {
    const double beat = (taps_.back() - taps_.front()) / double(taps_.size() - 1);
    setValue("tempo.bpm", float(juce::jlimit(30.0, 300.0, 60.0 / beat)));
  }
}

void Processor::setTuner(bool on) {
  if (on == tuner_) return;
  tuner_ = on;
  if (on) { wasMuted_ = engine.muted(); if (tunerMute) engine.setMute(true); }
  else engine.setMute(wasMuted_);
}

void Processor::timerCallback() {
  const int prog = midiProgram_.exchange(-1), scene = midiScene_.exchange(-1);
  if (prog >= 0 && prog < bank.size()) selectPatch(prog);
  if (scene >= 0) setScene(scene == 1);
  takes.poll();

  const int lat = engine.latencySamples();
  if (lat != seenLatency_) { seenLatency_ = lat; setLatencySamples(lat); }

  if (patch_ >= 0 && applied_.size() == bank.controlled().size()) {
    bool d = false;
    for (size_t k = 0; k < applied_.size() && !d; k++) {
      const int i = bank.controlled()[k];
      const auto* def = engine.param(i).def;
      const float span = def ? def->max - def->min : 1.0f;
      d = std::abs(value(i) - applied_[k]) > 1e-4f * span;
    }
    if (d != dirty_) { dirty_ = d; patchChanged.sendChangeMessage(); }
  }

  auto& perf = engine.perf();
  const uint32_t over = perf.overruns.load(), faults = perf.faults.load();
  if (over > seenOverruns_) logf(LogLevel::Warn, "audio", "%u block(s) over budget; worst %.0f us (%.0f%% of the block)", over - seenOverruns_, double(perf.peakUs.load()), 100.0 * double(perf.peakLoad.load()));
  if (faults > seenFaults_) logf(LogLevel::Error, "audio", "%u fault(s): a bad sample forced a reset", faults - seenFaults_);
  seenOverruns_ = over;
  seenFaults_ = faults;
}

juce::String Processor::report() const {
  auto& e = const_cast<gx::Engine&>(engine);
  auto& perf = e.perf();
  juce::String r;
  r << "version     Electric Guitar " << GX_VERSION << ", " << juce::SystemStats::getOperatingSystemName() << "\n";
  r << "machine     " << juce::SystemStats::getCpuModel().trim() << ", " << juce::SystemStats::getNumCpus() << " threads\n";
  const double sr = rate_ > 0 ? rate_ : 48000;
  if (host) {
    const DeviceInfo d = host->device();
    r << "device      " << (d.open ? d.type + " / " + d.name : juce::String("closed ") + d.error) << "\n";
    if (d.open) {
      r << "format      " << juce::String(juce::roundToInt(d.sampleRate)) << " Hz, " << d.block << " samples, " << d.bits << " bit\n";
      const double total = double(d.inLatency + d.outLatency + engine.latencySamples());
      r << "latency     in " << juce::String(1000.0 * d.inLatency / sr, 2) << " ms + out " << juce::String(1000.0 * d.outLatency / sr, 2) << " ms + dsp "
        << juce::String(1000.0 * engine.latencySamples() / sr, 2) << " ms = " << juce::String(1000.0 * total / sr, 2) << " ms reported round trip\n";
      r << "dropouts    " << d.xruns << " reported by the driver\n";
    }
  } else {
    r << "host        " << juce::PluginHostType().getHostDescription() << ", " << juce::String(juce::roundToInt(sr)) << " Hz, " << block_ << " samples\n";
    r << "latency     dsp " << juce::String(1000.0 * engine.latencySamples() / sr, 2) << " ms (" << engine.latencySamples() << " samples) reported to the host\n";
  }
  const auto probe = e.probe().result();
  if (probe.valid) r << "measured    " << juce::String(probe.ms, 2) << " ms round trip by loopback (" << juce::String(probe.samples, 1) << " samples, spread " << juce::String(probe.spreadSamples, 1) << ")\n";
  r << "cpu         " << juce::String(100.0 * double(perf.load.load()), 1) << " % of a block (" << juce::String(juce::roundToInt(perf.blockUs.load())) << " us), peak "
    << juce::String(100.0 * double(perf.peakLoad.load()), 1) << " %\n";
  r << "overruns    " << int(perf.overruns.load()) << " blocks over budget, " << int(perf.faults.load()) << " faults\n";
  r << "patch       " << patchName() << (sceneB_ ? " (B)" : " (A)") << (dirty_ ? " edited" : "") << "\n";
  r << "modules     ";
  for (int s = 0; s < engine.numSlots(); s++) {
    const auto& sl = engine.slot(s);
    if (sl.on < 0 || value(sl.on) > 0.5f) r << S(sl.info->tag) << " " << juce::String(double(perf.moduleUs[s].load()), 1) << "us  ";
  }
  r << "\nlog         " << S(gx::Log::get().path()) << "\n";
  return r;
}

}  // namespace gxapp

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new gxapp::Processor(); }
