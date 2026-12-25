// Recorded takes. Each is three files in Music/Electric Guitar, named by date, time and patch:
//   ... dry.wav   the guitar as the effects received it, after the input trim
//   ... wet.wav   what came out (mute does not silence it)
//   ... .json     patch, scene, every setting, levels and your note
// A dry take can be played back into the rig in place of the live guitar, to hear any patch or
// knob position on your own playing.
#pragma once
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace gxapp {

class Processor;

struct Take {
  juce::String id;                      // the files' common name
  juce::File dry, wet, meta;
  juce::String patch, note;             // patch: as shown, with scene and "edited"
  juce::Time when;
  double seconds = 0;
  float peakDb = -120;                  // of the dry signal
  bool clipped = false;                 // the interface's input was at full scale
  bool gaps = false;                    // samples were lost
};

class Takes {
 public:
  explicit Takes(Processor& p);
  ~Takes();

  // Message thread.
  void setFolder(const juce::File& f) { folder_ = f; rescan(); }
  juce::File folder() const { return folder_; }
  bool record();                        // stops playback; false: see message()
  void stopRecording();
  bool recording() const { return recording_; }
  double recordedSeconds() const;
  void poll();                          // processor timer: patch changes, takes that ended by themselves,
                                        // a new device sample rate during playback

  void rescan();
  const std::vector<Take>& list() const { return list_; }      // newest first
  void setNote(int index, const juce::String& note);
  bool remove(int index);               // to the system's bin

  bool play(int index);                 // loops until stopped
  void stopPlaying();
  juce::String playing() const { return playing_; }            // its id, or empty
  double position() const;              // 0..1

  juce::String message() const { return message_; }            // the last thing worth telling
  juce::ChangeBroadcaster changed;      // the list, recording, playback or the message

  // Audio thread: replaces the input while a take plays. The take already has its input trim, so
  // the trim about to be applied is divided out.
  void fillInput(float* l, float* r, int n, float trimDb);

 private:
  juce::var describe() const;
  void writeMeta(bool finished);
  void say(const juce::String& m) { message_ = m; }
  juce::String patchLabel() const;

  Processor& proc_;
  juce::File folder_;
  std::vector<Take> list_;
  juce::String message_;

  bool recording_ = false;
  Take now_;
  juce::var start_, changes_;           // settings when the take began; patches selected during it
  juce::String lastPatch_;

  juce::String playing_;
  juce::SpinLock lock_;                 // the audio thread only ever tries it
  std::vector<float> loop_;
  double loopRate_ = 0;
  std::atomic<int> pos_{ 0 }, length_{ 0 };
};

}  // namespace gxapp
