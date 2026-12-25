// What is sounding: turns the clean guitar signal into note strengths, about 45 times a second.
//
//   signal -> decimate to 11-16 kHz -> spectrum -> peaks -> fit with plucked-string templates
//                                   -> YIN, for the pitch of a single note
//
// The fit (non-negative least squares over all notes of the neck at once) is what separates a note
// from the overtones of a lower one. The spectrum's window starts at the last change of notes, so
// a new chord is not mixed with the one before it. Methods and sources: docs/listening.md.
// Not for the audio thread: about 0.2 ms per frame.
#pragma once
#include <array>
#include <complex>
#include <cstdint>
#include <vector>

namespace gx {

struct NoteFrame {
  static constexpr int kLow = 35, kCount = 52;     // B1 .. D6
  bool sounding = false;                 // clearly above the noise floor
  bool onset = false;                    // something was struck
  float age = 0;                         // seconds of signal since the notes last changed
  float level = -120;                    // dB, RMS over about 40 ms
  int single = -1;                       // MIDI number if one string explains all of it
  std::array<float, kCount> strength{};  // 1 = the loudest partial; square root of amplitude
};

class NoteFinder {
 public:
  NoteFinder();
  void prepare(double sampleRate);
  void reset();
  double frameRate() const { return fs_ / kHop; }
  float tuning() const { return float(tune_); }    // cents, the whole guitar against A = 440

  // Any number of samples at a time; fn(const NoteFrame&) once per frame.
  template <class Fn> void process(const float* x, int n, Fn&& fn) {
    for (int i = 0; i < n; i++)
      if (feed(x[i])) fn(static_cast<const NoteFrame&>(frame_));
  }

 private:
  static constexpr int kN = NoteFrame::kCount;
  static constexpr int kHop = 256, kSmall = 1024, kBig = 4096, kShort = 512;
  static constexpr int kPerSemi = 4, kGridLow = NoteFrame::kLow - 1, kGrid = 75 * kPerSemi;
  struct Size { int n = 0; std::vector<float> window; float gain = 1; };
  using Grid = std::array<float, size_t(kGrid)>;

  bool feed(float x);
  void analyse();
  void spectrum(const Size& s);                    // of the newest s.n samples, into mag_
  void grid(const Size& s, Grid& out, bool tune);
  bool struck();
  void fit(const Grid& y, bool fresh);
  int yin(int len);                                // MIDI number, or -1
  bool alone(int midi) const;

  double fs_ = 12000;
  int decim_ = 4;
  std::vector<float> fir_, in_;
  int inAt_ = 0, phase_ = 0;
  std::vector<float> h_;                           // decimated signal, newest at h_[at_ - 1]
  int at_ = 0, hop_ = 0;
  int64_t now_ = 0, from_ = 0, struckAt_ = -1;     // in decimated samples

  Size sizes_[4];                                  // 512 (onsets), 1024, 2048, 4096
  std::vector<std::complex<float>> buf_, twiddle_;
  std::vector<float> mag_, noise_, flux0_, flux1_;
  std::array<float, 12> fluxes_{};
  int fluxAt_ = 0;
  Grid before_{}, y_{};
  std::array<Grid, 5> small_{};                    // the short window's last few grids
  int smallAt_ = 0;
  bool pending_ = false;
  std::vector<float> atoms_;                       // kN rows of kGrid
  std::array<float, size_t(kN) * size_t(kN)> gram_{};
  std::array<float, size_t(kN)> x_{};
  std::vector<float> d_;
  double floor_ = -70, tune_ = 0;
  std::complex<double> tuneSum_{};
  double tuneWeight_ = 0;
  NoteFrame frame_;
};

}  // namespace gx
