// The plugin: a juce::AudioProcessor around gx::Engine. Host parameters mirror the engine's
// parameter list one to one, in real units; the engine itself never sees JUCE.
#pragma once
#include <atomic>
#include <string>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "engine.h"
#include "patches.h"
#include "Takes.h"

namespace gxapp {

inline juce::String S(const std::string& utf8) { return juce::String::fromUTF8(utf8.c_str(), int(utf8.size())); }
inline std::string U(const juce::String& s) { return s.toStdString(); }

// What the standalone app knows about the sound card. A plugin host tells us much less.
struct DeviceInfo {
  bool open = false;
  juce::String type, name, error;
  double sampleRate = 0;
  int block = 0, inLatency = 0, outLatency = 0, xruns = 0, bits = 0;
};

// Implemented by the standalone app; null inside a plugin host.
class StandaloneHost {
 public:
  virtual ~StandaloneHost() = default;
  virtual DeviceInfo device() const = 0;
  virtual bool power() const = 0;
  virtual void setPower(bool on) = 0;
  virtual void showAudioSettings() = 0;
};

class Processor : public juce::AudioProcessor, private juce::Timer {
 public:
  Processor();
  ~Processor() override;

  // ---- juce::AudioProcessor
  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }
  const juce::String getName() const override { return "Electric Guitar"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 12.0; }
  int getNumPrograms() override { return juce::jmax(1, bank.size()); }
  int getCurrentProgram() override { return juce::jmax(0, patch_); }
  void setCurrentProgram(int index) override { if (index != patch_) selectPatch(index); }
  const juce::String getProgramName(int index) override { return index >= 0 && index < bank.size() ? S(bank.at(index).name) : juce::String(); }
  void changeProgramName(int, const juce::String&) override {}
  void getStateInformation(juce::MemoryBlock& dest) override;
  void setStateInformation(const void* data, int size) override;

  // ---- the rig
  gx::Engine engine;
  gx::PatchBank bank;
  juce::AudioProcessorValueTreeState apvts;
  StandaloneHost* host = nullptr;

  // Parameters by engine index, in real units (switches 0 / 1, choices by index).
  float value(int i) const { return raw_[size_t(i)]->load(std::memory_order_relaxed); }
  void setValue(int i, float v);                       // message thread; tells the host
  void beginGesture(int i) { params_[size_t(i)]->beginChangeGesture(); }
  void endGesture(int i) { params_[size_t(i)]->endChangeGesture(); }
  float value(const char* id) const { const int i = engine.paramIndex(id); return i >= 0 ? value(i) : 0.0f; }
  void setValue(const char* id, float v) { const int i = engine.paramIndex(id); if (i >= 0) setValue(i, v); }
  std::vector<float> moduleValues(int slot) const;     // one module's parameters, for its pictures

  // ---- patches. Every patch has two scenes; where the file gives no B, B starts as a copy of A.
  int patch() const { return patch_; }
  bool sceneB() const { return sceneB_; }
  bool dirty() const { return dirty_; }
  void selectPatch(int index, bool sceneB = false);
  void stepPatch(int delta);
  void setScene(bool b);
  void revert() { if (patch_ >= 0) selectPatch(patch_, sceneB_); }
  int saveUserPatch(const juce::String& name, const juce::String& note);   // returns its index
  bool deleteUserPatch(int index);
  juce::String patchName() const { return patch_ >= 0 && patch_ < bank.size() ? S(bank.at(patch_).name) : juce::String("—"); }
  juce::ChangeBroadcaster patchChanged;                // selection, scene, dirty flag or bank contents

  // ---- for the panel
  void tapTempo();
  bool tunerMute = true;                               // silence the output while the tuner is up
  void setTuner(bool on);
  bool tuner() const { return tuner_; }
  double blockRate() const { return rate_; }
  int blockSize() const { return block_; }
  static juce::File dataDir();                         // settings, user patches, logs
  juce::PropertiesFile& settings();                    // window size, theme, and the standalone app's device
  juce::String report() const;                         // the diagnostics page as text
  Takes takes{ *this };                                // recording and playing back

 private:
  void timerCallback() override;
  juce::AudioProcessorValueTreeState::ParameterLayout layout();
  void applyValues(const std::vector<float>& v);
  void loadUserPatches();
  void storeUserPatches();

  std::vector<juce::RangedAudioParameter*> params_;    // by engine index
  std::vector<std::atomic<float>*> raw_;
  std::vector<float> scene_[2], applied_;
  int patch_ = -1;
  bool sceneB_ = false, dirty_ = false, tuner_ = false, wasMuted_ = false;
  juce::AudioBuffer<float> scratch_;
  double rate_ = 48000;
  int block_ = 0, looper_ = -1, band_ = -1, trim_ = -1;
  std::atomic<int> midiProgram_{ -1 }, midiScene_{ -1 };
  uint32_t seenOverruns_ = 0, seenFaults_ = 0;
  int seenLatency_ = -1;
  std::vector<double> taps_;
  std::unique_ptr<juce::PropertiesFile> settings_;
};

}  // namespace gxapp
