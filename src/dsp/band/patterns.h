// The band's repertoire: drum beats, fills, bass grooves, chord progressions and the styles that
// pair them. Pure data plus the music theory that turns it into notes; the sequencer
// (modules/band.cpp) and the panel both read it. The tables are in patterns.cpp, with the notation.
//
// Every pattern is written on a straight grid of sixteenths, four beats to the bar. Swing and
// triplet feels are a warp of the beat that belongs to the drum pattern and that the bass follows,
// so any bassline locks to any beat.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gx::band {

enum Inst : uint8_t { Kick, Snare, Rim, Clap, Hat, Pedal, Open, Ride, Bell, Crash, TomHi, TomMid, TomLo, Shaker, Tamb, Swish, kInsts };
enum Kit : uint8_t { BrushKit, SoftKit, DryKit, TightKit, RockKit, RoomKit, BoxKit, MachineKit, kKits };
enum Tone : uint8_t { Flats, Finger, Pick, Synth, Fuzz, kTones };
const char* kitName(int kit);
const char* toneName(int tone);

// Where the sixteenths of a beat fall. eighth: the second eighth, 0.5 straight to 2/3 shuffled.
// sixteenth: the off-sixteenth within each half, 0.5 straight. (2/3, 1/2) gives true triplets.
struct Feel {
  float eighth = 0.5f, sixteenth = 0.5f;
  double warp(double x) const;             // straight position in beats -> played position in beats
};

struct Hit {
  float at = 0;                            // sixteenths from the start of the pattern
  uint8_t inst = Kick, vel = 9;            // vel 1..9
  char orn = 0;                            // 'f' flam, 'd' drag: grace notes before the hit
};
struct Pattern {
  int bars = 1;
  std::vector<Hit> hits;                   // in time order
  std::vector<int> first;                  // index of the first hit of each beat, and one past the end
  int beats() const { return bars * 4; }
};
struct Beat {
  std::string name;
  int energy = 1;                          // 1 gentle .. 10 punchy
  Kit kit = SoftKit;
  float bpm = 100;
  Feel feel;
  float lay = 0;                           // ms the backbeat sits behind (+) or ahead (-) of the grid
  int fill = 0, crash = 0;                 // fill to use, and how hard the bar after it is hit (0..9)
  Pattern pat;
};
struct Fill { std::string name; Pattern pat; };   // one bar; only its last beats are used

struct Note {
  float at = 0, len = 1;                   // sixteenths
  int8_t degree = 1;                       // 1..7 of the chord's scale
  int8_t octave = 0, chroma = 0;           // octaves and semitones on top
  uint8_t vel = 7;                         // 1..9
  char kind = 0;                           // 0 degree, 'a' 'A' semitone below / above the next root, 'd' 'D' scale step, 'x' dead
  char join = 0;                           // '~' slide, '^' hammer-on from the note before
  bool tied = false;                       // held right up to the next note
};
struct Line { int bars = 1; std::vector<Note> notes; std::vector<int> first; int beats() const { return bars * 4; } };
struct Bass {
  std::string name;
  int energy = 1;
  Tone tone = Finger;
  int base = 28;                           // lowest root, MIDI: 28 is the open E
  bool blues = false;                      // major chords take a flat seventh
  float lay = 0;                           // ms behind the grid
  Line line, minorLine;                    // minorLine empty: the same line in both modes
  const Line& in(bool minor) const { return minor && !minorLine.notes.empty() ? minorLine : line; }
};

struct Chord {
  int8_t root = 0;                         // semitones above the tonic
  bool minor = false, dim = false, seventh = false;   // seventh: the flat one, whatever the key says
};
struct Progression {
  std::string name, major, minor;          // the two spellings in roman numerals
  std::vector<Chord> chords[2];            // [minor key], two per bar
  int bars(bool minorKey) const { return int(chords[minorKey ? 1 : 0].size()) / 2; }
};

struct Style {
  std::string name, feel;                  // feel: what it leans on
  int beat = 0, bass = 0, prog = 0;
  float bpm = 100;
};

const std::vector<Beat>& beats();
const std::vector<Fill>& fills();
const std::vector<Bass>& basses();
const std::vector<Progression>& progressions();
const std::vector<Style>& styles();

inline constexpr int kLowest = 28, kHighest = 55;   // E1 .. G3
// The seven notes of a chord's scale, semitones above its root: as many as possible from the key.
void chordScale(const Chord& c, bool minorKey, bool blues, int out[7]);
int rootNote(const Bass& b, int key, const Chord& c);      // the octave a bassline takes this chord in
int noteFor(const Bass& b, const Note& n, int key, bool minorKey, const Chord& now, const Chord& next);
std::string chordName(int key, bool minorKey, const Chord& c);
std::string noteName(int key, bool minorKey, int semis);

// Loudness trims in dB, measured by `gx band --calibrate` (trim.inc).
float beatTrim(int beat, int kit);
float bassTrim(int bass, int tone);

}  // namespace gx::band
