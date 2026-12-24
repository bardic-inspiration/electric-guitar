// Pitch detection for the tuner: YIN on a 2x decimated buffer, as in js/core/tuner.js.
// Runs on the UI thread over samples copied from the input scope.
#pragma once
#include <string>
#include <vector>

namespace gx {

struct Pitch {
  bool valid = false;
  float hz = 0;
  int note = 0;          // MIDI note number
  float cents = 0;       // offset from that note, -50..+50
  std::string name;      // "E2", "A#3"
};

class Tuner {
 public:
  // buf: mono samples at the device rate; 4096 gives a solid reading down to low E (and drop D).
  Pitch detect(const float* buf, int n, double sampleRate, float a4 = 440.0f);
  static std::string noteName(int midiNote);

 private:
  std::vector<float> x_, d_;
};

}  // namespace gx
