// The eight drum kits, as numbers for the synthesiser in drums.h, and the noise it draws on.
// Band levels and decay times of kicks, snares and hats were set against the median hit in the
// reference recordings' drum stems: DRY against The Number 4 and White Gloves, TIGHT against
// Reptilia, ROOM against Plug in Baby and Souvenirs, MACHINE against Regret (docs/band.md).
#include <complex>
#include <mutex>
#include "../analysis.h"
#include "../core/biquad.h"
#include "drums.h"

namespace gx::band {

// ---------- noise ----------

namespace {
constexpr float kOff = -100;

// Splits a loop into octave bands with circular filtering, so it still loops.
std::vector<float> split(const std::vector<float>& x, double fs) {
  const size_t n = x.size();
  std::vector<float> out(n * kBands, 0.0f);
  for (int b = 0; b < kBands; b++) {
    Biquad f1, f2;
    const double hz = std::min(125.0 * std::pow(2.0, b), 0.40 * fs);
    f1.set(Bq::Bandpass, hz, 1.1, 0, fs); f2.set(Bq::Bandpass, hz, 1.1, 0, fs);
    for (size_t i = n - std::min(n, size_t(fs * 0.08)); i < n; i++) f2.tick(f1.tick(x[i]));      // settle on the end of the loop
    double e = 0;
    for (size_t i = 0; i < n; i++) { const double y = f2.tick(f1.tick(x[i])); out[i * kBands + size_t(b)] = float(y); e += y * y; }
    const float g = float(1 / std::sqrt(e / double(n) + 1e-20));
    for (size_t i = 0; i < n; i++) out[i * kBands + size_t(b)] *= g;
  }
  return out;
}

// A plate: partials at irregular distances of about `gap` Hz, each with its own strength and phase.
std::vector<float> plate(int size, double fs, double from, double gap, uint32_t seed) {
  std::vector<std::complex<double>> x(size_t(size), 0.0);
  Rng r(seed);
  for (double hz = from; hz < std::min(19500.0, 0.46 * fs); hz += gap * (0.35 + 1.3 * double(r.uni()))) {
    const size_t k = size_t(hz * size / fs + 0.5);
    const double a = 0.15 + double(r.uni()) * double(r.uni()) * 2;
    x[k] += std::polar(a, kTau * double(r.uni()));
  }
  fft(x);
  std::vector<float> y(static_cast<size_t>(size));
  for (size_t i = 0; i < y.size(); i++) y[i] = float(x[i].real());
  return y;
}
}  // namespace

std::shared_ptr<const NoiseTables> NoiseTables::get(double sr) {
  static std::mutex lock;
  static std::vector<std::shared_ptr<const NoiseTables>> made;       // the last few sample rates used
  const std::lock_guard<std::mutex> hold(lock);
  for (auto& t : made)
    if (t->sr == sr) return t;
  auto t = std::make_shared<NoiseTables>();
  t->sr = sr;
  const int up = sr <= 50000 ? 1 : sr <= 100000 ? 2 : 4;
  t->size[White] = 32768 * up; t->size[Hats] = t->size[Cymbals] = 65536 * up;
  std::vector<float> white(static_cast<size_t>(t->size[White]));
  Rng r(0x5EED);
  for (float& v : white) v = r.bi();
  t->set[White] = split(white, sr);
  t->set[Hats] = split(plate(t->size[Hats], sr, 320, 21, 0xA7), sr);
  t->set[Cymbals] = split(plate(t->size[Cymbals], sr, 140, 9.5, 0xC7), sr);
  if (made.size() >= 3) made.erase(made.begin());
  made.push_back(t);
  return t;
}

// ---------- instruments ----------

namespace {
Bands all(float v) { Bands b; b.fill(v); return b; }
Bands plus(Bands b, float v) { for (float& x : b) x += v; return b; }
Bands tilt(Bands b, float perOctave) { for (int k = 0; k < kBands; k++) b[size_t(k)] += perOctave * float(k - 5); return b; }
Bands times(Bands b, float v) { for (float& x : b) x *= v; return b; }

// thump: the second mode, dB. air: the shell's noise around 200 Hz. click: the beater, dB around 3 kHz.
Spec kick(float hz, float t60, float sweep, float sweepMs, float thump, float air, float click, float clickMs = 14) {
  Spec s;
  s.tone = { { { hz, 0, t60 }, { hz * 1.93f, thump, t60 * 0.42f }, { hz * 3.1f, thump - 7, t60 * 0.2f } } };
  s.sweep = sweep; s.sweepMs = sweepMs;
  s.body.db = { air, air - 3, air - 11, air - 17, air - 22, air - 25, air - 28, air - 34 };
  s.body.t60 = { 0.16f, 0.13f, 0.11f, 0.12f, 0.14f, 0.16f, 0.16f, 0.12f };
  s.hit.db = { kOff, click - 12, click - 9, click - 5, click - 1, click, click - 6, click - 14 };
  s.hit.t60 = times(all(0.001f), clickMs);
  s.room = 0.10f; s.touch = 1.2f;
  return s;
}
// ring: the higher shell modes, dB. wires: level around 4 kHz. bright: dB per octave on the wires.
Spec snare(float hz, float t60, float ring, float wires, float wireT60, float bright, float snap) {
  Spec s;
  s.tone = { { { hz, -2.5f, t60 }, { hz * 1.52f, ring, t60 * 0.8f }, { hz * 1.93f, ring - 2, t60 * 0.75f }, { hz * 2.71f, ring - 4, t60 * 0.75f }, { hz * 3.67f, ring - 8, t60 * 0.7f } } };
  s.sweep = 1.28f; s.sweepMs = 9;
  s.body.db = plus(tilt({ -15, -9, -5, -1, 0, 0, -2, -12 }, bright), wires);
  s.body.t60 = times({ 0.55f, 0.6f, 0.7f, 0.85f, 1.0f, 1.0f, 1.0f, 0.9f }, wireT60);
  s.body.attack = 4;
  s.hit.db = plus({ -30, -14, -7, -4, -2, 0, -4, -12 }, snap);
  s.hit.t60 = all(0.018f);
  s.room = 0.28f; s.pan = 0.04f; s.touch = 1.1f;
  return s;
}
// a stick laid across the rim: a few short, hard partials
Spec rim(float hz, float t60, float db) {
  Spec s;
  s.tone = { { { hz, -3, t60 }, { hz * 1.79f, 0, t60 * 0.8f }, { hz * 2.63f, -4, t60 * 0.6f }, { hz * 4.1f, -9, t60 * 0.4f }, { hz * 0.44f, -7, t60 * 1.4f } } };
  s.hit.db = { kOff, kOff, -20, -14, -11, -12, -17, -26 };
  s.hit.t60 = all(0.012f);
  s.db = db; s.room = 0.3f; s.pan = 0.08f;
  return s;
}
Spec clap(float t60, float db, float room) {
  Spec s;
  s.body.db = { kOff, -26, -14, -3, 0, -5, -10, -18 };
  s.body.t60 = times({ 1, 1, 1, 1, 0.9f, 0.8f, 0.7f, 0.6f }, t60);
  s.bursts = 3; s.db = db; s.room = room; s.pan = -0.1f;
  return s;
}
// colour: dB per octave around 4 kHz. metal: strength of the low partials.
Spec hat(float t60, float colour, float metal, float db) {
  Spec s;
  s.body.set = NoiseTables::Hats;
  s.body.db = tilt({ kOff, kOff, -30 + metal, -24 + metal, -15 + metal, -2, 0, -7 }, colour);
  s.body.t60 = times({ 0.5f, 0.5f, 0.6f, 0.7f, 0.85f, 1.0f, 1.0f, 0.85f }, t60);
  s.body.attack = 0.6f;
  s.hit.db = { kOff, kOff, -28, -20, -14, -10, -10, -17 };
  s.hit.t60 = all(0.02f);
  s.db = db; s.pan = 0.42f; s.room = 0.10f; s.touch = 1.5f; s.wide = t60 > 0.2f;
  return s;
}
Spec pedal(float t60, float colour, float db) {
  Spec s = hat(t60, colour - 1.5f, 3, db);
  s.body.attack = 4;                                       // two plates closing, no stick
  s.hit.db = all(kOff);
  return s;
}
Spec ride(float hz, float t60, float wash, float db) {
  Spec s;
  s.tone = { { { hz, -11, t60 * 0.5f }, { hz * 1.47f, -13, t60 * 0.4f }, { hz * 2.09f, -14, t60 * 0.3f }, { hz * 3.56f, -15, t60 * 0.16f }, { hz * 0.34f, -17, t60 * 0.5f } } };
  s.body.set = NoiseTables::Cymbals;
  s.body.db = plus({ kOff, -28, -21, -15, -9, -3, -2, -8 }, wash);
  s.body.t60 = times({ 1, 1.1f, 1.1f, 1.0f, 0.85f, 0.6f, 0.42f, 0.25f }, t60);
  s.body.attack = 2.5f;
  s.hit.db = { kOff, kOff, -24, -15, -8, -2, -3, -9 };     // the tip of the stick
  s.hit.t60 = { 0.02f, 0.02f, 0.03f, 0.035f, 0.045f, 0.05f, 0.04f, 0.03f };
  s.db = db; s.pan = -0.42f; s.room = 0.08f; s.wide = true;
  return s;
}
Spec bell(float hz, float t60, float db) {
  Spec s = ride(hz, t60, -11, db);
  s.tone = { { { hz, -4, t60 * 0.55f }, { hz * 1.34f, -6, t60 * 0.5f }, { hz * 2.42f, -5, t60 * 0.4f }, { hz * 3.18f, -9, t60 * 0.3f }, { hz * 4.7f, -12, t60 * 0.2f } } };
  return s;
}
Spec crash(float t60, float colour, float db) {
  Spec s;
  s.body.set = NoiseTables::Cymbals;
  s.body.db = tilt({ -34, -24, -15, -8, -4, -1, 0, -4 }, colour);
  s.body.t60 = times({ 0.7f, 0.9f, 1.0f, 1.0f, 0.95f, 0.8f, 0.62f, 0.42f }, t60);
  s.body.attack = 7;                                       // a big plate takes a moment to open up
  s.hit.db = { kOff, -26, -16, -10, -8, -6, -5, -9 };
  s.hit.t60 = all(0.03f);
  s.db = db; s.pan = -0.18f; s.room = 0.10f; s.wide = true;
  return s;
}
Spec tom(float hz, float t60, float pan, float stick, float db) {
  Spec s;
  s.tone = { { { hz, 0, t60 }, { hz * 1.5f, -8, t60 * 0.6f }, { hz * 1.98f, -13, t60 * 0.4f }, { hz * 2.9f, -18, t60 * 0.3f } } };
  s.sweep = 1.35f; s.sweepMs = 28;
  s.body.db = { -20, -16, -19, -24, -29, -34, -38, -46 };
  s.body.t60 = all(0.14f);
  s.hit.db = plus({ -30, -14, -7, -3, 0, -1, -6, -14 }, stick);
  s.hit.t60 = all(0.014f);
  s.db = db; s.pan = pan; s.room = 0.26f;
  return s;
}
Spec shaker(float ms, float db) {
  Spec s;
  s.body.db = { kOff, kOff, kOff, -26, -12, -2, 0, -4 };
  s.body.t60 = all(ms * 0.001f);
  s.body.attack = 14;
  s.db = db; s.pan = -0.4f; s.room = 0.08f;
  return s;
}
Spec tamb(float t60, float db) {
  Spec s;
  s.tone = { { { 4120, -14, t60 }, { 5380, -13, t60 * 0.8f }, { 7230, -14, t60 * 0.7f }, { 9100, -16, t60 * 0.6f } } };
  s.body.set = NoiseTables::Hats;
  s.body.db = { kOff, kOff, -34, -22, -14, -6, 0, -3 };
  s.body.t60 = all(t60);
  s.body.attack = 3;
  s.db = db; s.pan = 0.45f; s.room = 0.14f;
  return s;
}
// a brush drawn across the head
Spec swish(float t60, float db) {
  Spec s;
  s.body.db = { kOff, -20, -10, -4, 0, -1, -5, -13 };
  s.body.t60 = all(t60);
  s.body.attack = 75;
  s.db = db; s.pan = -0.1f; s.room = 0.12f; s.wide = true;
  return s;
}

using Kits = std::array<KitSpec, kKits>;
Kits build() {
  Kits k;
  {
    KitSpec& q = k[BrushKit];
    q.inst[Kick] = kick(61, 0.40f, 1.9f, 14, -11, -14, -36, 8);
    Spec s = snare(196, 0.17f, -9, -6, 0.16f, -1.5f, -12);          // brushes land spread out: no snap, more hair
    s.tone[0].db = -7; s.body.attack = 7; s.db = 4;
    q.inst[Snare] = s;
    q.inst[Rim] = rim(1080, 0.05f, -9);
    q.inst[Clap] = clap(0.10f, -10, 0.2f);
    q.inst[Hat] = hat(0.12f, -1.5f, 0, -17);
    q.inst[Pedal] = pedal(0.13f, -1, -14);
    q.inst[Open] = hat(0.5f, -1.5f, 2, -20);
    q.inst[Ride] = ride(1010, 2.2f, -5, -17);
    q.inst[Bell] = bell(820, 1.6f, -19);
    q.inst[Crash] = crash(1.7f, -1.5f, -14);
    q.inst[TomHi] = tom(172, 0.34f, 0.25f, -18, -3); q.inst[TomMid] = tom(131, 0.4f, -0.05f, -18, -3); q.inst[TomLo] = tom(92, 0.5f, -0.4f, -18, -3);
    q.inst[Shaker] = shaker(45, -21); q.inst[Tamb] = tamb(0.12f, -20); q.inst[Swish] = swish(0.36f, -9);
    q.room = { 0.45f, 4200, 0.34f };
    q.drive = 4; q.squeeze = 0.4f; q.jitterMs = 3.5f; q.jitterDb = 1.4f;
  }
  {
    KitSpec& q = k[SoftKit];
    q.inst[Kick] = kick(60, 0.44f, 2.2f, 13, -10, -13, -27, 10);
    q.inst[Snare] = snare(203, 0.26f, -9, -14, 0.24f, -1, -9);
    q.inst[Rim] = rim(1020, 0.055f, -6);
    q.inst[Clap] = clap(0.12f, -9, 0.25f);
    q.inst[Hat] = hat(0.13f, -1, 0, -17);
    q.inst[Pedal] = pedal(0.14f, -1, -15);
    q.inst[Open] = hat(0.55f, -1, 2, -19);
    q.inst[Ride] = ride(1090, 2.4f, -4, -16);
    q.inst[Bell] = bell(840, 1.7f, -18);
    q.inst[Crash] = crash(1.9f, -1, -12);
    q.inst[TomHi] = tom(168, 0.42f, 0.25f, -14, -2); q.inst[TomMid] = tom(128, 0.5f, -0.05f, -14, -2); q.inst[TomLo] = tom(88, 0.62f, -0.4f, -14, -2);
    q.inst[Shaker] = shaker(50, -20); q.inst[Tamb] = tamb(0.13f, -17); q.inst[Swish] = swish(0.36f, -10);
    q.room = { 0.4f, 4800, 0.30f };
    q.drive = 4; q.squeeze = 0.4f; q.jitterMs = 3.2f; q.jitterDb = 1.3f;
  }
  {                                                       // tea towels on everything, close microphones
    KitSpec& q = k[DryKit];
    q.inst[Kick] = kick(58, 0.38f, 2.6f, 11, -8, -11, -28, 10);
    q.inst[Snare] = snare(214, 0.27f, -10, -13, 0.23f, -0.5f, -11);
    q.inst[Rim] = rim(990, 0.045f, -5);
    q.inst[Clap] = clap(0.09f, -8, 0.1f);
    q.inst[Hat] = hat(0.13f, -1, 1, -18);
    q.inst[Pedal] = pedal(0.14f, -1, -16);
    q.inst[Open] = hat(0.4f, -1, 2, -19);
    q.inst[Ride] = ride(1040, 1.5f, -5, -16);
    q.inst[Bell] = bell(800, 1.2f, -18);
    q.inst[Crash] = crash(1.3f, -1, -12);
    q.inst[TomHi] = tom(158, 0.24f, 0.25f, -12, 0); q.inst[TomMid] = tom(118, 0.28f, -0.05f, -12, 0); q.inst[TomLo] = tom(82, 0.34f, -0.4f, -12, 0);
    q.inst[Shaker] = shaker(42, -20); q.inst[Tamb] = tamb(0.10f, -18); q.inst[Swish] = swish(0.3f, -11);
    q.room = { 0.18f, 5200, 0.20f };
    q.drive = 4.5f; q.squeeze = 0.45f; q.jitterMs = 2.8f; q.jitterDb = 1.1f;
  }
  {
    KitSpec& q = k[TightKit];
    q.inst[Kick] = kick(54, 0.34f, 3.0f, 12, -7, -11, -20, 12);
    q.inst[Snare] = snare(222, 0.23f, -7, -10, 0.25f, 0, -7);
    q.inst[Rim] = rim(1100, 0.05f, -4);
    q.inst[Clap] = clap(0.12f, -6, 0.2f);
    q.inst[Hat] = hat(0.12f, 0, 0, -16);
    q.inst[Pedal] = pedal(0.13f, 0, -15);
    q.inst[Open] = hat(0.5f, 0, 1, -17);
    q.inst[Ride] = ride(1130, 2.0f, -3, -15);
    q.inst[Bell] = bell(880, 1.5f, -16);
    q.inst[Crash] = crash(1.6f, 0, -9);
    q.inst[TomHi] = tom(182, 0.34f, 0.25f, -9, 0); q.inst[TomMid] = tom(136, 0.4f, -0.05f, -9, 0); q.inst[TomLo] = tom(94, 0.48f, -0.4f, -9, 0);
    q.inst[Shaker] = shaker(42, -19); q.inst[Tamb] = tamb(0.13f, -15); q.inst[Swish] = swish(0.3f, -11);
    q.room = { 0.3f, 6200, 0.30f };
    q.drive = 5; q.squeeze = 0.5f; q.jitterMs = 2.2f; q.jitterDb = 0.9f;
  }
  {
    KitSpec& q = k[RockKit];
    q.inst[Kick] = kick(55, 0.40f, 3.3f, 13, -6, -10, -13, 13);
    q.inst[Snare] = snare(198, 0.27f, -4, -8, 0.29f, 0, -5);
    q.inst[Rim] = rim(1060, 0.055f, -4);
    q.inst[Clap] = clap(0.15f, -6, 0.3f);
    q.inst[Hat] = hat(0.14f, 0.5f, 1, -15);
    q.inst[Pedal] = pedal(0.15f, 0, -14);
    q.inst[Open] = hat(0.65f, 0.5f, 2, -16);
    q.inst[Ride] = ride(1180, 2.4f, -2, -13);
    q.inst[Bell] = bell(900, 1.7f, -14);
    q.inst[Crash] = crash(2.0f, 0.5f, -7);
    q.inst[TomHi] = tom(165, 0.5f, 0.3f, -7, 1); q.inst[TomMid] = tom(122, 0.6f, -0.05f, -7, 1); q.inst[TomLo] = tom(82, 0.75f, -0.45f, -7, 1);
    q.inst[Shaker] = shaker(42, -18); q.inst[Tamb] = tamb(0.14f, -14); q.inst[Swish] = swish(0.3f, -11);
    q.room = { 0.6f, 6500, 0.44f };
    q.drive = 6; q.squeeze = 0.6f; q.jitterMs = 2.2f; q.jitterDb = 0.9f;
  }
  {                                                       // the same drummer in a hall, microphones far away
    KitSpec& q = k[RoomKit];
    q = k[RockKit];
    q.inst[Kick] = kick(51, 0.46f, 3.0f, 15, -6, -9, -15, 13);
    q.inst[Snare] = snare(184, 0.34f, -4, -9, 0.33f, -0.5f, -6);
    q.inst[Crash] = crash(2.6f, 0, -7);
    q.inst[Ride] = ride(1120, 2.8f, 0, -13);
    for (Spec& s : q.inst) s.room *= 1.7f;
    q.inst[Kick].room = 0.26f;
    q.room = { 1.35f, 5200, 0.62f };
    q.drive = 7; q.squeeze = 0.65f; q.jitterMs = 2.8f; q.jitterDb = 1.0f;
  }
  {                                                       // a preset box from the seventies: a handful of tuned circuits
    KitSpec& q = k[BoxKit];
    q.inst[Kick] = kick(66, 0.22f, 1.25f, 8, -30, kOff, -32, 5);
    Spec s = snare(236, 0.07f, -14, -9, 0.11f, 0.5f, -14);
    s.sweep = 1; q.inst[Snare] = s;
    q.inst[Rim] = rim(1660, 0.03f, -7);
    q.inst[Clap] = clap(0.08f, -9, 0.05f);
    q.inst[Hat] = hat(0.06f, 1.5f, -6, -19);
    q.inst[Pedal] = pedal(0.04f, 1.5f, -19);
    q.inst[Open] = hat(0.22f, 1.5f, -6, -21);
    q.inst[Ride] = hat(0.3f, 1.5f, -4, -23);
    q.inst[Bell] = bell(1180, 0.3f, -18);
    q.inst[Crash] = crash(0.7f, 1, -16);
    q.inst[TomHi] = tom(240, 0.16f, 0.2f, -40, -4); q.inst[TomMid] = tom(180, 0.2f, 0, -40, -4); q.inst[TomLo] = tom(128, 0.24f, -0.2f, -40, -4);
    q.inst[Shaker] = shaker(35, -21); q.inst[Tamb] = tamb(0.07f, -20); q.inst[Swish] = swish(0.2f, -14);
    for (Spec& t : q.inst) t.touch = 0.3f;
    q.room = { 0.5f, 3800, 0.22f };
    q.drive = 3; q.squeeze = 0.2f; q.jitterMs = 0; q.jitterDb = 0.2f;
  }
  {                                                       // mid-eighties digital drums
    KitSpec& q = k[MachineKit];
    q.inst[Kick] = kick(56, 0.30f, 3.6f, 9, -12, -16, -14, 9);
    Spec s = snare(206, 0.16f, -6, -6, 0.21f, 1, -5);
    s.body.attack = 1; q.inst[Snare] = s;
    q.inst[Rim] = rim(1720, 0.035f, -5);
    q.inst[Clap] = clap(0.16f, -4, 0.35f);
    q.inst[Hat] = hat(0.12f, 1, -3, -14);
    q.inst[Pedal] = pedal(0.13f, 1, -15);
    q.inst[Open] = hat(0.42f, 1, -2, -16);
    q.inst[Ride] = ride(1240, 1.1f, -2, -14);
    q.inst[Bell] = bell(562, 0.5f, -12);
    q.inst[Crash] = crash(1.4f, 1, -8);
    q.inst[TomHi] = tom(190, 0.34f, 0.35f, -14, 0); q.inst[TomMid] = tom(140, 0.4f, 0, -14, 0); q.inst[TomLo] = tom(98, 0.46f, -0.35f, -14, 0);
    for (int t : { TomHi, TomMid, TomLo }) { q.inst[size_t(t)].sweep = 1.8f; q.inst[size_t(t)].sweepMs = 45; }
    q.inst[Shaker] = shaker(35, -19); q.inst[Tamb] = tamb(0.10f, -15); q.inst[Swish] = swish(0.2f, -13);
    for (Spec& t : q.inst) t.touch = 0.4f;
    q.room = { 0.42f, 7500, 0.24f };
    q.drive = 5; q.squeeze = 0.4f; q.jitterMs = 0; q.jitterDb = 0.15f;
  }
  // the metal against the skins, set by the balance of the drum stems as a whole
  static const float metal[kKits] = { 2, 4, 6, 4, 4, 3, 1, 3 };
  for (int i = 0; i < kKits; i++)
    for (int m : { Hat, Pedal, Open, Ride, Bell, Crash }) k[size_t(i)].inst[size_t(m)].db += metal[i];
  return k;
}
}  // namespace

const KitSpec& kitSpec(int kit) {
  static const Kits kits = build();
  return kits[size_t(clamp(kit, 0, int(kKits) - 1))];
}

}  // namespace gx::band
