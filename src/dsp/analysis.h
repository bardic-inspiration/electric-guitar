// Offline helpers for the tests and the gx tool: test signals that behave like a guitar, loudness
// and spectrum measurement, WAV files. Nothing here runs on the audio thread.
#pragma once
#include <complex>
#include <string>
#include <vector>

namespace gx {

struct Audio {
  double sr = 48000;
  std::vector<float> l, r;       // r empty: mono
  int frames() const { return int(l.size()); }
  bool stereo() const { return !r.empty(); }
};

// ---- signals ----
// One plucked string (Karplus-Strong with a pickup-shaped tone). vel 0..1, bright 0..1.
// mute > 0 damps it like a palm on the bridge.
std::vector<float> pluck(double hz, double seconds, double sr, float vel = 0.8f, float bright = 0.6f, float mute = 0, unsigned seed = 1);
// Phrases, peaking near 0.25 like a guitar plugged into an interface with sensible gain:
//   "mixed"  chords, single notes and a low riff: the reference for levelling patches
//   "chords" open chord strums   "lead" single notes up the neck   "riff" palm-muted low strings
//   "arp"    picked arpeggio     "soft" quiet fingerpicking, about 12 dB down
//   "song"   G D Em C, strummed round and round
Audio phrase(const std::string& kind, double sr, double seconds = 6.0);
std::vector<float> sine(double hz, double seconds, double sr, float amp);
std::vector<float> whiteNoise(double seconds, double sr, float amp, unsigned seed = 7);
std::vector<float> sweep(double f0, double f1, double seconds, double sr, float amp);

// ---- measurement ----
void fft(std::vector<std::complex<double>>& x, bool inverse = false);   // size must be a power of two
// Power spectrum averaged over Hann windows of `size` samples (Welch). Returns size/2+1 bins.
std::vector<double> powerSpectrum(const float* x, int n, int size = 4096);
// Loudness in LUFS (BS.1770 K-weighting, 400 ms blocks, absolute and relative gates).
double loudness(const Audio& a);
double loudness(const std::vector<float>& mono, double sr);
double rmsDb(const float* x, int n);
double peakDb(const float* x, int n);

// A compact description of how something sounds, used for regression tests.
struct Fingerprint {
  double lufs = -120, peak = -120, crest = 0;
  double width = 0;              // 0 mono .. 1 fully decorrelated
  double tail = -120;            // level of the last half second, dB
  std::vector<double> bands;     // octave bands 63 Hz .. 8 kHz, dB relative to the total
  static constexpr int kBands = 8;
};
Fingerprint fingerprint(const Audio& a);

// ---- files ----
bool writeWav(const std::string& path, const Audio& a, int bits = 24);   // 16, 24 or 32 (float)
bool readWav(const std::string& path, Audio& a, std::string* error = nullptr);

}  // namespace gx
