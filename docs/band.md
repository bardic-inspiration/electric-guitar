# The band: how it was made and measured

Nobody has listened to it. Claude has no audio input, so the drums and the bass were built from measurements of recordings and checked with measurements of the result. Whether it grooves is for a player to say.

## What was measured

Sixteen of the songs the patches are named after, on 25 December 2026: 30-second previews, split with Demucs (`htdemucs_6s`) as in [reference-audio.md](reference-audio.md), then `scripts/reference/band.py`. The clips and stems are not in the repository.

A digit is how hard that sixteenth is hit on average over the clip (9 most), a dot almost never. "Notes" is bass attacks per bar.

| Song | BPM | Kick | Snare | Bass notes, sounding |
|---|---|---|---|---|
| White Gloves | 91 (uncertain) | `6...\|....\|.25.\|...3` | `2..2\|5...\|.124\|5..1` | 5.1, 78 % |
| The Number 4 | 82 | `4..1\|..8.\|..6.\|1..1` | `2...\|7.2.\|.52.\|8.11` | 6.2, 85 % |
| Guitar Town | 82 | `1.7.\|1.7.\|1.7.\|1.6.` | `8.1.\|8.11\|7.1.\|711.` | 10.1, 69 % |
| Semi-Charmed Life | 102 | `6.21\|..16\|115.\|1...` | `4.2.\|8.11\|1131\|7121` | 7.6, 89 % |
| Sketch for Summer | 108 | `62..\|7142\|52..\|7152` | `4...\|8.3.\|4...\|7.3.` | 4.8, 29 % |
| Souvenirs | 128 | `3..1\|1...\|14..\|8...` | `2...\|91..\|111.\|2...` | 8.3, 53 % |
| Regret | 130 | `62..\|1.71\|..72\|1.1.` | `5...\|7.5.\|1.7.\|7.2.` | 9.3, 95 % |
| Friday I'm in Love | 136 | `8.7.\|1.7.\|4.3.\|..1.` | `2.2.\|7.2.\|1.1.\|71..` | 10.7, 97 % |
| Plug in Baby | 136 | `7.5.\|..2.\|7.5.\|..2.` | `3.2.\|811.\|3.2.\|7...` | 9.2, 98 % |
| 12:51 | 145 | `8...\|..2.\|4.4.\|....` | `4...\|8.3.\|2.2.\|8.2.` | 10.6, 92 % |
| Lady Writer | 148 | `7...\|1.3.\|3.5.\|2.3.` | `3...\|6.2.\|2.21\|7.1.` | 10.9, 73 % |
| Just Like Heaven | 151 | `8.6.\|1.7.\|3.5.\|1...` | `2.2.\|8.2.\|1.2.\|7...` | 9.3, 97 % |
| Weird Fishes | 153 | `6.2.\|....\|....\|....` | `1...\|8..3\|....\|8..3` | 6.6, 78 % |
| Kool Thing | 157 | `3.51\|..5.\|3.61\|1.1.` | `1111\|6111\|1.2.\|7..3` | 7.1, 94 % |
| Reptilia | 158 | `8...\|....\|..7.\|....` | `6...\|7...\|..5.\|7...` | 7.0, 95 % |
| Age of Consent | 162 | `6...\|6...\|6...\|6...` | `3...\|8.1.\|3.2.\|6.3.` | 13.1, 96 % |

The low figures between the hits are partly bleed between bands and stems. Attacks sat mostly within 10 ms of the grid; the last sixteenth of the beat comes about 14 ms late in White Gloves and 23 ms late in Semi-Charmed Life, a light swing. The tempo finder is easily fooled by half and double time, so the fast songs were given a tempo to start from.

What was taken from this: tempi, straight or swung sixteenths, how full the hi-hat and the bass are, which beats lean ahead or behind. The patterns themselves are original, or are the common property of their genre (a train beat, a one drop, a walking blues, disco octaves). No recorded part was transcribed.

## Drums

A hit is a few swept, decaying sines plus noise in octave bands, each band with its own level and decay. That is also how the recorded hits were measured (`band.py hits`), so the kits could be set directly against the median hit. Example, the snare of the TIGHT kit against Reptilia, in dB:

| ms after the hit | 125 | 250 | 500 | 1k | 2k | 4k | 8k |
|---|---|---|---|---|---|---|---|
| Reptilia, 6 to 15 | -8 | -1 | -7 | -11 | -13 | -10 | -12 |
| TIGHT, 6 to 15 | -13 | -1 | -5 | -11 | -12 | -13 | -12 |
| Reptilia, 60 to 100 | -21 | -21 | -26 | -26 | -23 | -16 | -17 |
| TIGHT, 60 to 100 | -33 | -18 | -28 | -32 | -27 | -27 | -27 |

(The recording has the room and the hi-hat's bleed in it; the synthesised hit is measured without its room, and dies faster.) Whole drum mixes against the drum stems, dB against the total:

| | 63 | 125 | 250 | 500 | 1k | 2k | 4k | 8k |
|---|---|---|---|---|---|---|---|---|
| Sixteen recordings, lowest | -8 | -10 | -14 | -20 | -29 | -25 | -20 | -24 |
| median | -6 | -5 | -9 | -14 | -19 | -19 | -13 | -14 |
| highest | -2 | -3 | -5 | -9 | -14 | -13 | -11 | -9 |
| Ten styles, lowest | -6 | -9 | -9 | -14 | -20 | -22 | -20 | -20 |
| highest | -3 | -5 | -6 | -10 | -13 | -14 | -13 | -13 |

Cymbals are several hundred fixed partials rather than white noise. Repeats differ slightly in tuning, colour, level and timing; what is random is computed from the position in the song, so the same song always renders the same.

## Bass

A plucked string as a waveguide with two polarisations, a pickup, and a small amplifier; the synth voice is two saws and a square. Notes are in tune within 4 cents from E1 to G3 on every tone. Octave spectra, dB against the total:

| | 63 | 125 | 250 | 500 | 1k | 2k |
|---|---|---|---|---|---|---|
| White Gloves, The Number 4 | -10 | -1 | -11 | -28 | -42 | -50 |
| FLATS (Dub Soul) | -9 | -2 | -6 | -24 | -41 | -65 |
| Median of the sixteen | -6 | -3 | -11 | -25 | -39 | -45 |
| FINGER (Walking) | -11 | -3 | -4 | -17 | -30 | -51 |
| Reptilia | -14 | -1 | -7 | -20 | -29 | -37 |
| PICK (Garage Eighths) | -9 | -3 | -5 | -13 | -19 | -33 |

They are brighter around 500 Hz than the records on purpose: the bass has to be heard on small speakers without the rest of a mix.

## Levels

`gx band --calibrate` renders every beat on every kit and every bassline on every tone and stores the trims in `src/dsp/band/trim.inc`: drums at -25.5 LUFS, bass at -26, which together is about 2 dB under a patch at the default master volume. A test fails if a pattern drifts from that. Run it (twice, the bus compressor makes it slightly non-linear) after changing anything in `src/dsp/band`.

## Adding to it

Patterns, basslines, progressions and styles are text tables at the top of `src/dsp/band/patterns.cpp`, with the notation explained there. The host knows a beat by its place in the list, so inserting one moves those after it in saved sessions. Calibrate afterwards.
