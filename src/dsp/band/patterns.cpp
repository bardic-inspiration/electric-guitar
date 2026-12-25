#include "patterns.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Drums. One lane per instrument, "K 8...|..5.|8...|....": a digit is a hit (1 a ghost note, 9 an
// accent), f a flam and d a drag, both at 8. Bars and spaces are only for reading. A lane shorter
// than the pattern repeats.
//
// Bass. Tokens in time order, degree:length with the length in sixteenths:
//   1..7 degree of the chord's scale   + - octave up / down (may repeat)   # b semitone up / down (prefix)
//   a A  semitone below / above the next chord's root      d D  the scale step below / above it
//   x dead note    r rest    ~ slide into this note, ^ hammer-on (prefix)
//   after the length: ! loud   ? soft   s staccato   _ held into the next note
//
// Progressions. Roman numerals, a bar each; two joined by a slash share a bar. In the minor
// spelling III, VI and VII are the natural minor's.
//
// All of it was written for this program. docs/band.md says which recordings were measured for
// feel (tempo, density, swing, where the backbeat sits); no recorded part is reproduced.

namespace gx::band {
namespace {

struct BeatRow { const char* name; int energy; Kit kit; float bpm, eighth, sixteenth, lay; int fill, crash; const char* lanes; };
constexpr float kTri = 2.0f / 3.0f;

enum { FBrush, FRim, FSoul, FToms, FSnare, FBox, FDub, FShuffle, FTrain, FPunk, kFillCount };

const char* const kKitNames[kKits] = { "BRUSH", "SOFT", "DRY", "TIGHT", "ROCK", "ROOM", "BOX", "MACHINE" };
const char* const kToneNames[kTones] = { "FLATS", "FINGER", "PICK", "SYNTH", "FUZZ" };

// gentle to punchy
const BeatRow kBeats[] = {
  { "Feather", 1, BrushKit, 68, 0.5f, 0.54f, 6, FBrush, 0,
    "W 6...|4...|6...|4...  6...|4...|6...|5..." " ; S ....|5..2|....|5.2.  ....|5..2|..2.|5..." " ; K 5...|....|4...|....  5...|....|4..3|...." " ; P ....|4...|....|4..." },
  { "Rim Bossa", 1, SoftKit, 68, 0.5f, 0.5f, 0, FRim, 0,
    "K 6..3|6..3|6..3|6..3" " ; I 6..6|..6.|..6.|.5.." " ; H 4353|4353|4353|4353" " ; A 3.4.|3.4.|3.4.|3.4." },
  { "Six Eight", 2, SoftKit, 58, kTri, 0.5f, 6, FRim, 3,
    "K 7...|....|6.3.|....  7...|....|6...|..4." " ; I ....|6...|....|6...  ....|6...|....|6.3." " ; H 643.|543.|643.|543." },
  { "Rhythm Box", 2, BoxKit, 104, 0.5f, 0.5f, 0, FBox, 0,
    "K 8...|....|6..6|....  8...|....|6..6|..5." " ; I ....|6..4|....|6...  ....|6..4|....|6.4." " ; H 6353|6353|6353|6353" " ; A ..4.|..4.|..4.|..4." },
  { "One Drop", 3, DryKit, 74, 0.5f, 0.6f, 4, FDub, 4,
    "K ....|8...|....|8...  ....|8...|....|8..3" " ; I ....|7...|....|7..3  ....|7..4|..4.|7..." " ; H 5.53|6.53|5.53|6.53" " ; O ....|....|....|....  ....|....|..3.|...." },
  { "Slow Twelve", 3, SoftKit, 60, kTri, 0.5f, 8, FShuffle, 5,
    "K 8...|..4.|7.4.|....  8...|..4.|7.4.|..3." " ; S ....|7...|....|7.1.  ....|7..1|....|7.2." " ; R 645.|645.|645.|645." " ; P ....|4...|....|4..." },
  { "Dub Soul", 4, DryKit, 82, 0.5f, 0.55f, 11, FSoul, 4,
    "K 8...|...5|..7.|....  8..4|....|..7.|.4.." " ; S ....|7...|.1..|7..1  ....|7..1|.1..|7.1." " ; H 6.4.|6.4.|6.4.|6.43" },
  { "Late Night", 4, SoftKit, 88, 0.5f, 0.58f, 9, FSoul, 5,
    "K 8..3|....|7.5.|....  8..3|....|7..5|...3" " ; S ....|7.12|.2..|7..2  ....|7.1.|.2..|7.22" " ; H 6343|5343|6343|534.  6343|5343|6343|5343" " ; O ....|....|....|...4  ....|....|....|...." },
  { "Train", 5, BrushKit, 104, 0.5f, 0.52f, 0, FTrain, 4,
    "K 7...|6...|7...|6..." " ; S 3273|3273|3273|3273  3273|3273|3273|3275" " ; P ..4.|..4.|..4.|..4." },
  { "Shuffle", 5, TightKit, 118, 0.655f, 0.5f, 5, FShuffle, 6,
    "K 8...|7.4.|8...|7.4." " ; S ..2.|8.2.|..2.|8.2.  ..2.|8.2.|..2.|8.3." " ; H 7.4.|7.4.|7.4.|7.4." },
  { "Jangle", 5, TightKit, 136, 0.5f, 0.5f, 0, FSnare, 6,
    "K 8.6.|....|8.5.|....  8.6.|....|8.5.|..5." " ; S ....|8...|....|8..." " ; H 6.4.|6.4.|6.4.|6.4." " ; M ....|6...|....|6.3." },
  { "Skipping", 6, TightKit, 152, 0.5f, 0.52f, -2, FSoul, 6,
    "K 8.5.|....|..7.|....  8...|..5.|..7.|.5.." " ; S ....|8..3|.2..|8..2  ....|8..3|.3..|8.3." " ; H 6.4.|6.4.|6.4.|6.4." " ; E 5...|....|....|....  ....|....|....|...." },
  { "Four Square", 6, SoftKit, 122, 0.5f, 0.53f, 2, FSoul, 6,
    "K 8..4|..7.|8..4|..7." " ; S 7...|8...|7...|8...  7...|8...|7...|8..3" " ; M 5.7.|5.7.|5.7.|5.7." },
  { "Motorik", 6, DryKit, 148, 0.5f, 0.5f, 0, FSnare, 5,
    "K 8.7.|..7.|8.7.|..7." " ; S ....|8...|....|8..." " ; H 6.6.|6.6.|6.6.|6.6." },
  { "Tom Drive", 7, DryKit, 146, 0.5f, 0.5f, -2, FToms, 6,
    "K 8...|7...|8...|7..." " ; S ....|8...|....|8..." " ; L ..6.|..6.|..6.|..66  ..6.|..6.|..6.|.66." " ; H 6464|6464|6464|6464" },
  { "Pocket", 7, TightKit, 100, 0.5f, 0.545f, 6, FSoul, 6,
    "K 9..5|....|..8.|.6..  9..5|....|.68.|...." " ; S ....|8..2|.2.2|8..2  ....|8..2|.2..|8.2." " ; H 7475|7475|7475|747.  7475|7475|7475|7475" " ; O ....|....|....|...5  ....|....|....|...." },
  { "Disco Floor", 7, TightKit, 116, 0.5f, 0.5f, 0, FSnare, 6,
    "K 9...|8...|9...|8..." " ; S ....|8...|....|8..." " ; C ....|6...|....|6..." " ; H 65.5|65.5|65.5|65.5" " ; O ..7.|..7.|..7.|..7." },
  { "Drum Machine", 7, MachineKit, 126, 0.5f, 0.5f, 0, FBox, 6,
    "K 9...|9...|9...|9...  9...|9...|9...|9.67" " ; S ....|9...|....|9..." " ; C ....|7...|....|7...  ....|7...|....|7..5" " ; H 6354|6354|6354|6354" },
  { "Garage", 8, TightKit, 156, 0.5f, 0.5f, -3, FSnare, 7,
    "K 9...|....|9...|....  9...|....|9.8.|...." " ; S ....|9...|....|9..." " ; H 8.6.|8.6.|8.6.|8.6." },
  { "Slow Wall", 8, RoomKit, 132, 0.5f, 0.5f, 4, FToms, 8,
    "K 9...|..7.|....|..7.  9...|..7.|...7|..7." " ; S ....|....|9...|....  ....|....|9...|...3" " ; R 7.5.|7.5.|7.5.|7.5." " ; X 6...|....|....|....  ....|....|....|...." },
  { "Straight Rock", 8, RockKit, 124, 0.5f, 0.5f, 0, FToms, 8,
    "K 9...|....|9.8.|....  9...|...6|9.8.|...." " ; S ....|9...|....|9..." " ; H 8.6.|8.6.|8.6.|8.6.  8.6.|8.6.|8.6.|8..." " ; O ....|....|....|....  ....|....|....|..7." },
  { "Big Crash", 9, RoomKit, 128, 0.5f, 0.5f, 0, FToms, 9,
    "K 9.7.|....|9.7.|..6.  9.7.|....|..98|...." " ; S ....|9...|....|9..." " ; O 8...|7...|8...|7..." " ; H ..5.|..5.|..5.|..5." },
  { "Gallop", 9, RockKit, 138, 0.5f, 0.5f, -2, FToms, 9,
    "K 9.77|..77|9.77|..77" " ; S ....|9...|....|9..." " ; R 8...|8...|8...|8..." " ; E ..5.|..5.|..5.|..5." },
  { "Rush", 10, RockKit, 184, 0.5f, 0.5f, -4, FPunk, 9,
    "K 9...|..8.|..9.|....  9...|..8.|8.9.|...." " ; S ....|9...|....|9..." " ; O 8.6.|8.6.|8.6.|8.6." },
};

const char* const kFills[kFillCount][2] = {
  { "Brush",   "W 6...|4...|....|...." " ; S ....|5...|4.24|4344" " ; K 5...|....|5...|..4." " ; P ....|4...|....|4..." },
  { "Rim",     "K 6...|....|6...|..4." " ; I ....|6...|..5.|5.5." " ; Y ....|....|....|...3" " ; H 4...|4...|4...|4..." },
  { "Soul",    "K 8...|....|8...|7..." " ; S ....|7..2|7.27|...." " ; T ....|....|....|67.." " ; Y ....|....|....|..6." " ; L ....|....|....|...7" " ; H 6...|6...|6...|...." },
  { "Toms",    "K 9...|8...|9...|9..." " ; S 8...|8...|9988|...." " ; T ....|....|....|98.." " ; L ....|....|....|..99" },
  { "Snare",   "K 9...|8...|9...|9..." " ; S ....|8...|7.7.|8899" },
  { "Box",     "K 8...|....|8...|8..." " ; S ....|8...|..6.|6788" " ; H 6.6.|6.6.|6.6.|...." " ; T ....|....|6.6.|...." },
  { "Dub",     "K ....|8...|....|8..." " ; I ....|7...|..6.|...." " ; T ....|....|...6|6..." " ; L ....|....|....|.66." " ; H 5.5.|5.5.|5...|...." },
  { "Shuffle", "K 8...|7...|8...|7..." " ; S ....|8...|766.|...." " ; Y ....|....|....|87.." " ; L ....|....|....|..8." " ; H 7...|7...|....|...." },
  { "Train",   "K 7...|6...|7...|6..." " ; S 3273|3273|5355|6678" },
  { "Punk",    "K 9...|....|9...|9..." " ; S ....|9...|9999|9999" " ; O 8...|....|....|...." },
};

struct BassRow { const char* name; int energy; Tone tone; int base; bool blues; float lay; const char* line; const char* minor; };
const BassRow kBasses[] = {
  { "Long Notes", 1, Flats, 28, false, 4, "1:14 r:2", nullptr },
  { "Slow Fifths", 1, Flats, 28, false, 5, "1:6 5-:2? 5-:6 1:2?  1:6 5-:2? 3:4 a:4", nullptr },
  { "Bossa Fifths", 2, Flats, 28, false, 2, "1:3 1:1? 5:3 5:1? 1:3 1:1? 5:3 d:1?", nullptr },
  { "Lullaby", 2, Finger, 28, false, 4, "1:6 5:2? 1+:4 5:4  1:6 5:2? 3:4 d:2 a:2?", nullptr },
  { "Slow Arc", 2, Finger, 33, false, 3, "1:4_ 5:2_ 1+:4_ 5:2_ 3:4_  1:4_ 5:2_ 7:4_ 5:2_ 2:4_", nullptr },
  { "Two Step", 3, Finger, 28, false, 0, "1:3 r:1 5-:3 r:1 1:3 r:1 5-:3 r:1  1:3 r:1 5-:3 r:1 1:3 r:1 d:2 a:2", nullptr },
  { "Drone", 3, Pick, 28, false, 2, "1:2_ 1:2_? 1:2_ 1:2_? 1:2_ 1:2_? 1:2_ 1:2_?", nullptr },
  { "Dub Roots", 3, Flats, 28, false, 8, "1:3 r:1 1:2 3:2 5:3 r:1 3:2 1:2?  1:3 r:3 5-:2 7-:3 r:1 1:3 r:1", nullptr },
  { "Slow Blues", 4, Finger, 28, true, 7, "1:4 3:4 5:4 6:2 5:2?  1:4 3:4 5:4 6:2 a:2", "1:4 3:4 5:4 7:2 5:2?  1:4 3:4 5:4 4:2 a:2" },
  { "Dub Soul", 4, Flats, 33, false, 12, "1:4 r:3 7:1? ~1+:4 r:2 5:2  1:3 r:3 3:1? ^4:1 5:4 r:2 a:2?", nullptr },
  { "Late Night", 4, Finger, 28, true, 9, "1:3 r:1 x:1? r:1 5-:1 1:3 r:1 1:1? 3:2 5:2  1:3 r:2 x:1? 7-:1 1:3 r:2 1:1? 5-:2 a:1", nullptr },
  { "Walking", 5, Finger, 28, true, 3, "1:4 3:4 5:4 6:4  7:4 6:4 5:4 a:4", "1:4 2:4 3:4 5:4  7:4 5:4 3:4 a:4" },
  { "Boogie", 5, Finger, 28, true, 2, "1:2 1:2? 3:2 3:2? 5:2 5:2? 6:2 5:2?  1:2 1:2? 3:2 3:2? 5:2 6:2? 5:2 a:2", "1:2 1:2? 3:2 3:2? 5:2 5:2? 7:2 5:2?  1:2 1:2? 3:2 3:2? 5:2 7:2? 5:2 a:2" },
  { "Falling Eighths", 5, Pick, 33, false, 0, "1+:2 1+:2? 7:2 7:2? 5:2 5:2? 3:2 2:2?  1+:2 1+:2? 7:2 5:2? 6:2 5:2? 3:2 d:2", nullptr },
  { "Backbeat Skip", 6, Finger, 28, false, 1, "1:3 1:1? 3:2 5:1 6:1? 1+:2 x:1? 5:1 3:2 a:2  1:3 5-:1? 6-:2 1:2 r:1 1:1 3:2 4:1 #4:1? 5:2", nullptr },
  { "Root Eighths", 6, Pick, 28, false, -1, "1:2! 1:2 1:2 1:2 1:2! 1:2 1:2 1:2", nullptr },
  { "Motorik Pulse", 6, Pick, 28, false, 0, "1:2 1:2? 1:2 1:2? 1:2 1:2? 1+:2s 1:2?  1:2 1:2? 1:2 1:2? 1:2 1:2? 5:2s 1:2?", nullptr },
  { "High Line", 7, Pick, 38, false, 0, "5:2! 5:2 5:2 3:2 5:2 5:2 3:2 2:2  1:2! 1:2 1:2 2:2 3:4 2:2 1:2  5:2! 5:2 5:2 6:2 5:2 3:2 5:2 3:2  1:2! 1:2 2:2 3:2 2:6 1:2?", nullptr },
  { "Disco Octaves", 7, Finger, 28, false, 0, "1:2 1+:2s 1:2 1+:2s 1:2 1+:2s 1:1 1:1? 1+:2s  1:2 1+:2s 1:2 1+:2s 5-:2 5:2s 7-:2 7:2s", nullptr },
  { "Synth Pulse", 7, Synth, 28, false, 0, "1:2 1:1? 1:1 1+:1 1:1? 1:2 1:2 1:1? 1:1 1+:1 1:1? 5:1 1:1?", nullptr },
  { "Slap Sixteens", 8, Finger, 28, true, 1, "1:2! x:1? 1:1 r:2 7-:1 1:1 x:1? 1+:1s r:1 x:1? 5:1 7:1 1+:2s  1:2! x:1? 1:1 r:1 x:1? 7-:1 1:1 r:2 3:1 ^4:1 5:1s x:1? 7-:1 a:1", nullptr },
  { "Garage Eighths", 8, Pick, 28, false, -2, "1:2s! 1:2s 1:2s 1:2s 1:2s! 1:2s 1:2s 1:2s  1:2s! 1:2s 1:2s 1:2s 3:2s! 3:2s 2:2s d:2s", nullptr },
  { "Gallop", 9, Fuzz, 28, false, -1, "1:2! 1:1 1:1 1:2! 1:1 1:1 1:2! 1:1 1:1 1:2! 1:1 1:1  1:2! 1:1 1:1 1:2! 1:1 1:1 1:2! 3:1 3:1 5:2! 3:1 2:1", nullptr },
  { "Fuzz Riff", 10, Fuzz, 28, true, 0, "1:3! 1:1 3:2 4:2 1:2! 7-:2 1:2 r:2  1:3! 1:1 5:2 4:2 ~3:2! 1:2 7-:4", nullptr },
};

const char* const kProgs[][3] = {
  { "One chord",   "I", "i" },
  { "Sway",        "I I IV IV", "i i iv iv" },
  { "Lift",        "I bVII", "i VII" },
  { "Soul vamp",   "ii7 V7", "i7 IV7" },
  { "Drift",       "I iii", "i VI" },
  { "Pop",         "I V vi IV", "i VI III VII" },
  { "Fifties",     "I vi IV V", "i VI iv V7" },
  { "Late pop",    "vi IV I V", "VI VII i i" },
  { "Three chord", "I IV V IV", "i iv v iv" },
  { "Pendulum",    "I I V V", "i i v v" },
  { "Two five",    "ii7 V7 I I", "iio V7 i i" },
  { "Descent",     "I bVII bVI V", "i VII VI V7" },
  { "Canon",       "I V vi iii IV I IV V", "i v VI III iv i iv V7" },
  { "Twelve bar",  "I7 I7 I7 I7 IV7 IV7 I7 I7 V7 IV7 I7 V7", "i i i i iv iv i i VI V7 i V7" },
};

struct StyleRow { const char *name, *feel, *beat, *bass, *prog; float bpm; };
const StyleRow kStyles[] = {
  { "Ballad",       "Jazz club, brushes",         "Feather",       "Slow Fifths",     "Fifties",     66 },
  { "Bossa",        "Bossa nova",                 "Rim Bossa",     "Bossa Fifths",    "Two five",    68 },
  { "Lullaby",      "Slow six-eight",             "Six Eight",     "Lullaby",         "Pop",         58 },
  { "Music Box",    "The Durutti Column",         "Rhythm Box",    "Slow Arc",        "Drift",      106 },
  { "Reggae",       "Roots one drop",             "One Drop",      "Dub Roots",       "Sway",        74 },
  { "Slow Blues",   "Twelve-eight blues",         "Slow Twelve",   "Slow Blues",      "Twelve bar",  60 },
  { "Dub Soul",     "Khruangbin",                 "Dub Soul",      "Dub Soul",        "Soul vamp",   84 },
  { "Late Night",   "Khruangbin, slower funk",    "Late Night",    "Late Night",      "Lift",        88 },
  { "Country",      "Steve Earle",                "Train",         "Two Step",        "Three chord", 104 },
  { "Shuffle",      "Chicago blues",              "Shuffle",       "Walking",         "Twelve bar", 118 },
  { "Jangle",       "The Cure",                   "Jangle",        "Falling Eighths", "Pop",        138 },
  { "Skipping",     "Radiohead",                  "Skipping",      "Slow Arc",        "Descent",    152 },
  { "Motown",       "Sixties soul",               "Four Square",   "Backbeat Skip",   "Fifties",    122 },
  { "Motorik",      "Krautrock, Built To Spill",  "Motorik",       "Motorik Pulse",   "One chord",  148 },
  { "Post-Punk",    "New Order, The Cure",        "Tom Drive",     "High Line",       "Late pop",   146 },
  { "Funk",         "Seventies funk",             "Pocket",        "Slap Sixteens",   "One chord",  100 },
  { "Disco",        "Seventies disco",            "Disco Floor",   "Disco Octaves",   "Late pop",   116 },
  { "Synth Pop",    "New Order",                  "Drum Machine",  "Synth Pulse",     "Pop",        126 },
  { "Garage",       "The Strokes",                "Garage",        "Garage Eighths",  "Three chord", 156 },
  { "Shoegaze",     "Alcest",                     "Slow Wall",     "Drone",           "Drift",      132 },
  { "Rock",         "Sonic Youth, Third Eye Blind", "Straight Rock", "Root Eighths",  "Pop",        124 },
  { "Gallop",       "Muse",                       "Gallop",        "Gallop",          "Descent",    138 },
};

// ---------- reading the notation ----------

int instOf(char c) {
  static const char* const letters = "KSICHPOREXTYLAMW";   // in the order of Inst (E bell, X crash)
  const char* at = std::strchr(letters, c);
  return at ? int(at - letters) : -1;
}

[[noreturn]] void bad(const char* what, const char* where) {
  std::fprintf(stderr, "band pattern \"%s\": %s\n", where, what);
  std::abort();                                            // a typo in the tables above: found by any test run
}

Pattern lanes(const char* text, const char* name) {
  struct Lane { int inst; std::string steps; };
  std::vector<Lane> all;
  size_t longest = 0;
  for (const char* p = text; *p;) {
    while (*p == ' ' || *p == ';') p++;
    if (!*p) break;
    Lane l{ instOf(*p), {} };
    if (l.inst < 0) bad("unknown instrument", name);
    for (p++; *p && *p != ';'; p++) if (*p != ' ' && *p != '|') l.steps += *p;
    if (l.steps.empty() || l.steps.size() % 16) bad("a lane must be whole bars", name);
    longest = std::max(longest, l.steps.size());
    all.push_back(l);
  }
  Pattern pat;
  pat.bars = int(longest / 16);
  for (const Lane& l : all)
    for (size_t i = 0; i < longest; i++) {
      const char c = l.steps[i % l.steps.size()];
      if (c == '.') continue;
      Hit h;
      h.at = float(i); h.inst = uint8_t(l.inst);
      if (c >= '1' && c <= '9') h.vel = uint8_t(c - '0');
      else if (c == 'f' || c == 'd') { h.vel = 8; h.orn = c; }
      else bad("unreadable step", name);
      pat.hits.push_back(h);
    }
  std::stable_sort(pat.hits.begin(), pat.hits.end(), [](const Hit& a, const Hit& b) { return a.at < b.at; });
  for (int b = 0, k = 0; b <= pat.beats(); b++) {
    while (k < int(pat.hits.size()) && pat.hits[size_t(k)].at < float(b * 4)) k++;
    pat.first.push_back(b == pat.beats() ? int(pat.hits.size()) : k);
  }
  return pat;
}

Line notes(const char* text, const char* name) {
  Line line;
  double at = 0;
  bool afterRest = false;
  for (const char* p = text; *p;) {
    while (*p == ' ') p++;
    if (!*p) break;
    Note n;
    if (*p == '~' || *p == '^') n.join = *p++;
    while (*p == '#' || *p == 'b') n.chroma = int8_t(n.chroma + (*p++ == '#' ? 1 : -1));
    const char c = *p++;
    const bool rest = c == 'r';
    if (c >= '1' && c <= '7') n.degree = int8_t(c - '0');
    else if (std::strchr("aAdDx", c)) n.kind = c;
    else if (!rest) bad("unreadable note", name);
    while (*p == '+' || *p == '-') n.octave = int8_t(n.octave + (*p++ == '+' ? 1 : -1));
    if (*p++ != ':') bad("a note needs a length", name);
    char* end = nullptr;
    const double len = std::strtod(p, &end);
    p = end;
    double gate = 0.92;
    for (; *p && *p != ' '; p++) {
      if (*p == '!') n.vel = 9;
      else if (*p == '?') n.vel = 5;
      else if (*p == 's') gate = 0.5;
      else if (*p == '_') { gate = 1; n.tied = true; }
      else bad("unreadable note", name);
    }
    if (len <= 0) bad("a note needs a length", name);
    n.at = float(at); n.len = float(len * gate);
    at += len;
    // a slide or a hammer-on needs the note before it still sounding: no lift in between
    if (n.join && !line.notes.empty() && !afterRest) { line.notes.back().len = n.at - line.notes.back().at; line.notes.back().tied = true; }
    afterRest = rest;
    if (!rest) line.notes.push_back(n);
  }
  if (at < 16 || std::fmod(at, 16.0) != 0) bad("a line must be whole bars", name);
  line.bars = int(at / 16);
  for (int b = 0, k = 0; b <= line.beats(); b++) {
    while (k < int(line.notes.size()) && line.notes[size_t(k)].at < float(b * 4)) k++;
    line.first.push_back(b == line.beats() ? int(line.notes.size()) : k);
  }
  return line;
}

// "ii7", "bVII", "iio", "V7": root, quality, seventh
Chord chord(const std::string& t, bool minorKey, const char* name) {
  Chord c;
  size_t i = 0;
  int flat = 0;
  while (i < t.size() && t[i] == 'b') { flat++; i++; }
  std::string num;
  while (i < t.size() && std::strchr("iIvV", t[i])) num += t[i++];
  if (num.empty()) bad("unreadable chord", name);
  c.minor = num[0] == 'i' || num[0] == 'v';
  for (char& ch : num) ch = char(ch == 'i' ? 'I' : ch == 'v' ? 'V' : ch);
  static const char* const names[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
  static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, natural[7] = { 0, 2, 3, 5, 7, 8, 10 };
  int deg = -1;
  for (int k = 0; k < 7; k++) if (num == names[k]) deg = k;
  if (deg < 0) bad("unreadable chord", name);
  c.root = int8_t((minorKey ? natural : major)[deg] - flat);
  for (; i < t.size(); i++) {
    if (t[i] == '7') c.seventh = true;
    else if (t[i] == 'o') { c.dim = true; c.minor = true; }
    else bad("unreadable chord", name);
  }
  return c;
}

std::vector<Chord> chords(const char* text, bool minorKey) {
  std::vector<Chord> out;
  std::string word;
  for (const char* p = text;; p++) {
    if (*p && *p != ' ') { word += *p; continue; }
    if (!word.empty()) {
      const size_t slash = word.find('/');
      const Chord a = chord(word.substr(0, slash), minorKey, text);
      out.push_back(a);
      out.push_back(slash == std::string::npos ? a : chord(word.substr(slash + 1), minorKey, text));
      word.clear();
    }
    if (!*p) break;
  }
  return out;
}

template <class V> int indexOf(const V& v, const char* name) {
  for (size_t i = 0; i < v.size(); i++) if (v[i].name == name) return int(i);
  bad("a style names something that is not there", name);
}

#include "trim.inc"
}  // namespace

const char* kitName(int kit) { return kKitNames[std::clamp(kit, 0, int(kKits) - 1)]; }
const char* toneName(int tone) { return kToneNames[std::clamp(tone, 0, int(kTones) - 1)]; }

double Feel::warp(double x) const {
  const double beat = std::floor(x), half = x - beat < 0.5 ? 0.0 : 1.0;
  double q = 2 * (x - beat) - half;                        // within this eighth
  q = q < 0.5 ? 2 * q * sixteenth : sixteenth + (2 * q - 1) * (1 - double(sixteenth));
  return beat + (half == 0 ? q * eighth : eighth + q * (1 - double(eighth)));
}

const std::vector<Beat>& beats() {
  static const std::vector<Beat> all = [] {
    std::vector<Beat> v;
    for (const BeatRow& r : kBeats) v.push_back({ r.name, r.energy, r.kit, r.bpm, { r.eighth, r.sixteenth }, r.lay, r.fill, r.crash, lanes(r.lanes, r.name) });
    return v;
  }();
  return all;
}
const std::vector<Fill>& fills() {
  static const std::vector<Fill> all = [] {
    std::vector<Fill> v;
    for (const auto& f : kFills) v.push_back({ f[0], lanes(f[1], f[0]) });
    return v;
  }();
  return all;
}
const std::vector<Bass>& basses() {
  static const std::vector<Bass> all = [] {
    std::vector<Bass> v;
    for (const BassRow& r : kBasses) v.push_back({ r.name, r.energy, r.tone, r.base, r.blues, r.lay, notes(r.line, r.name), r.minor ? notes(r.minor, r.name) : Line{} });
    return v;
  }();
  return all;
}
const std::vector<Progression>& progressions() {
  static const std::vector<Progression> all = [] {
    std::vector<Progression> v;
    for (const auto& p : kProgs) v.push_back({ p[0], p[1], p[2], { chords(p[1], false), chords(p[2], true) } });
    return v;
  }();
  return all;
}
const std::vector<Style>& styles() {
  static const std::vector<Style> all = [] {
    std::vector<Style> v;
    for (const StyleRow& s : kStyles) v.push_back({ s.name, s.feel, indexOf(beats(), s.beat), indexOf(basses(), s.bass), indexOf(progressions(), s.prog), s.bpm });
    return v;
  }();
  return all;
}

// ---------- notes ----------

void chordScale(const Chord& c, bool minorKey, bool blues, int out[7]) {
  static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, natural[7] = { 0, 2, 3, 5, 7, 8, 10 };
  const auto inKey = [&](int semis) {
    const int pc = ((c.root + semis) % 12 + 12) % 12;
    for (int k : minorKey ? natural : major) if (k == pc) return true;
    return false;
  };
  const auto pick = [&](int first, int second) { return inKey(first) || !inKey(second) ? first : second; };
  out[0] = 0;
  out[1] = pick(2, 1);
  out[2] = c.minor ? 3 : 4;
  out[3] = pick(5, 6);
  out[4] = c.dim ? 6 : 7;
  out[5] = c.minor ? pick(8, 9) : pick(9, 8);
  out[6] = c.seventh || (blues && !c.minor) ? 10 : pick(10, 11);
  if (out[3] == out[4]) out[3] = 5;
}

int rootNote(const Bass& b, int key, const Chord& c) { return b.base + (((key + c.root - b.base) % 12) + 12) % 12; }

int noteFor(const Bass& b, const Note& n, int key, bool minorKey, const Chord& now, const Chord& next) {
  const int root = rootNote(b, key, now), to = rootNote(b, key, next);
  int scale[7], midi = root;
  switch (n.kind) {
    case 'a': midi = to - 1 >= kLowest ? to - 1 : to + 1; break;
    case 'A': midi = to + 1; break;
    case 'd':
    case 'D': {
      chordScale(next, minorKey, b.blues, scale);
      midi = n.kind == 'D' ? to + scale[1] : to - 12 + scale[6];
      if (midi < kLowest) midi = to + scale[1];
      break;
    }
    case 'x': break;
    default:
      chordScale(now, minorKey, b.blues, scale);
      midi = root + scale[n.degree - 1] + n.chroma + 12 * n.octave;
  }
  while (midi < kLowest) midi += 12;
  while (midi > kHighest) midi -= 12;
  return midi;
}

std::string noteName(int key, bool minorKey, int semis) {
  static const char* const sharp[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
  static const char* const flat[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
  const int major = (key + (minorKey ? 3 : 0)) % 12;       // the relative major decides the spelling
  const bool flats = major == 5 || major == 10 || major == 3 || major == 8 || major == 1;
  return (flats ? flat : sharp)[((key + semis) % 12 + 12) % 12];
}

std::string chordName(int key, bool minorKey, const Chord& c) {
  return noteName(key, minorKey, c.root) + (c.dim ? "dim" : c.minor ? "m" : "") + (c.seventh ? "7" : "");
}

float beatTrim(int beat, int kit) { return kBeatTrim[beat][kit]; }
float bassTrim(int bass, int tone) { return kBassTrim[bass][tone]; }

}  // namespace gx::band
