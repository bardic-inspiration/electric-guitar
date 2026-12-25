# Reference audio: measuring the songs the patches are named after

Claude has no audio input, so this gives it something objective to compare a patch against: download a preview of the song, split out the guitar with Demucs, transcribe what the guitar plays, play that same part through the patch, and compare the two spectra. `scripts/reference/reference.py` does all of it.

On 24 December 2026 the 43 song patches were measured this way and 22 of them were adjusted. Nobody has listened to the result: it is a measured correction, not a voicing by ear.

**The guitar stem has some bleed.** The project owner listened to the Reptilia stem and judged it alright to work with, provided that is kept in mind. Every guitar-stem figure here includes that bleed.

## Where the audio comes from

| Source | Result |
|---|---|
| Spotify connector | No audio. Track links, length, BPM and playback control only. |
| Spotify embed page | **Works.** `open.spotify.com/embed/track/<id>` contains a `p.scdn.co/mp3-preview/...` link: about 30 s, stereo, 44.1 kHz, 96 kbit/s MP3. Tested on three songs. |
| iTunes search | Returns preview links, but the clips are on `audio-ssl.itunes.apple.com`, which the cloud environment blocks. |
| Deezer search | Reachable. No preview link for the one song tried. |
| YouTube | Reachable. Getting audio from it was not tried. |

Spotify chooses which 30 seconds you get, so a clip may miss the riff a patch is based on.

## Full mixes

Band figures are dB relative to the clip's total between 40 Hz and 10 kHz. Width is side level against mid level; closer to zero is wider.

| Song | 40–120 | 120–300 | 300–800 | 800–2000 | 2000–5000 | 5000–10000 | Peak vs average | Width |
|---|---|---|---|---|---|---|---|---|
| Reptilia | -8.2 | -3.2 | -8.8 | -8.7 | -11.0 | -16.8 | 11.3 dB | -16.3 dB |
| Ceremony | -12.5 | -2.9 | -10.8 | -6.9 | -9.5 | -15.9 | 14.8 dB | -6.4 dB |
| Plug in Baby | -4.7 | -9.2 | -6.4 | -10.0 | -7.5 | -14.6 | 10.7 dB | -9.9 dB |

These include bass, drums and vocals, so they say little about the guitar alone.

## Reptilia, guitar split out

Demucs 4.1.0, six-stem model `htdemucs_6s`, on four CPU cores: 21 s for the 30 s clip.

| Band (Hz) | Full mix | Guitar stem |
|---|---|---|
| 40–120 | -8.2 | -16.6 |
| 120–300 | -3.2 | -5.2 |
| 300–800 | -8.8 | -5.6 |
| 800–2000 | -8.7 | -5.5 |
| 2000–5000 | -11.0 | -9.4 |
| 5000–10000 | -16.8 | -34.6 |
| Width | -16.3 | -11.5 |

- **Mids:** energy is nearly even from 120 to 2000 Hz. That fits the patch note, "both live in the mids".
- **Both guitars are in the one stem.** Demucs does not separate one guitar from another, so the figures describe the pair, not a single part.
- **Do not set treble from it.** The lack of energy above 5 kHz may be the amp and speaker, or Demucs giving those highs to other stems.
- **Drums are a possible source of the bleed.** Attacks in the guitar and drum stems partly line up (correlation 0.55), but the parts may simply be played together.

## Comparing a patch with its record

Comparing a patch on the built-in test phrase with a stem playing something else says little: which notes are played decides most of the balance below 800 Hz. So the part is taken from the record:

1. **Transcribe the stem** with [basic-pitch](https://github.com/spotify/basic-pitch) (its ONNX model): start, length, pitch and strength of every note. Bleed gets transcribed too, which helps: a bass note that leaked into the stem is also in the part the patch plays.
2. **Play the notes on the string model** the test phrases are made of (`gx render --notes`), giving a dry guitar signal of the same part.
3. **Render it through the patch** and compare third-octave levels with the stem from 125 Hz to 4 kHz (the two end bands at half weight). Only the shape is compared, not the level. Power is averaged over left and right instead of taken from their sum, where chorus and doubling would cancel.

### The string model is brighter than a guitar

Played this way, every patch came out thinner and brighter than its record, by a similar amount:

| Band (Hz) | 125 | 250 | 500 | 1000 | 2000 | 4000 |
|---|---|---|---|---|---|---|
| Patch minus record, median of 43 songs (dB) | -2.2 | -5.0 | -3.9 | +2.8 | +4.8 | +9.3 |

Forty-three patches being wrong in the same direction is less likely than the one thing they share being off: the string model. Reading its code suggests why (its upper harmonics ring for seconds and its pickup resonance is a 9.5 dB peak), but that was not checked against a real guitar. Rolling the dry signal off at 6 dB per octave above 500 Hz removes most of the shared difference (RMS gap over all songs 6.9 → 4.8 dB; rolling off from 300 Hz does as well, from 1 kHz a little worse at 5.3). That corrected signal is what the patches were measured and fitted on.

What all patches still share after that (within 3 dB) is subtracted as well, so the comparison only ever asks how a patch differs from its record *relative to the rest of the bank*. This leaves the overall voicing of the bank where it was: the measurement cannot tell a string model that is too bright from a bank that is too bright. **A dry recording of a real guitar would settle that**, and would replace the roll-off with a measured correction. The app can now make one: **REC**, then the `dry.wav` in `Music/Electric Guitar` (see "Recording yourself" in the README). None has been used here yet.

### Fitting

For each patch `reference.py fit` moves only the smooth tone controls the patch already uses (amp bass, mid, treble and presence, EQ, mic position, drive tone, a low-pass filter's cutoff, and the cabinet's high cut where it reaches below 4 kHz), by a least-squares fit on measured sensitivities. It aims to close 60 % of the gap, limits each control's travel (a quarter turn for a knob, 5 dB for an EQ band), and penalises movement, so a noisy stem cannot throw a patch far. Changes smaller than 0.05 of a knob or 1 dB are dropped. Gain, compression, modulation, delay and reverb were left alone: the stems are not a sound basis for them.

## Results

"Gap" is the RMS difference between patch and record over 125 Hz to 4 kHz, in dB, after the shared part is removed.

| Patch | Gap before | after | Changed |
|---|---|---|---|
| Lady Writer | 3.7 | 2.9 | bass 0.57 → 0.41, mid 0.62 → 0.67, treble 0.52 → 0.44, mic 0.58 → 0.51 |
| Guitar Town | 4.7 | 3.8 | treble 0.58 → 0.53, EQ mid 2 → 0 (half of the fit: the guitar is sparse in the clip) |
| White Gloves | 6.5 | 4.7 | bass 0.65 → 0.4, mid 0.55 → 0.67, treble 0.44 → 0.3, presence 0.3 → 0.19, mic 0.38 → 0.17 |
| The Number 4 | 5.1 | 4.4 | treble 0.5 → 0.35 |
| Mariella | 3.3 | 2.9 | bass 0.36 → 0.26, mic 0.45 → 0.35 |
| Age of Consent | 6.6 | 5.0 | treble 0.72 → 0.85, presence 0.6 → 0.54, EQ mid +2 at 3 kHz → -2 at 3.45 kHz, EQ high 4 → 0.5, mic 0.7 → 0.5 |
| Regret | 3.3 | 2.9 | treble 0.58 → 0.68, EQ mid 0 → 1 |
| Sketch for Summer | 7.0 | 5.1 | treble 0.56 → 0.31, mic 0.5 → 0.32 |
| Sketch for Dawn | 7.4 | 5.9 | mid 0.55 → 0.3, treble 0.36 → 0.28, EQ mid -1 → 2.5, EQ high -8 → -6, mic 0.3 → 0.43 |
| Otis | 5.6 | 4.7 | bass 0.55 → 0.62, mid 0.5 → 0.39, treble 0.6 → 0.41 |
| Hard To Explain | 6.2 | 4.7 | treble 0.5 → 0.6, EQ low -6 → -5, EQ mid freq 1100 → 1340, EQ high -3 → 0, mic 0.35 → 0.54, cab high cut 4000 → 4500 |
| Reptilia | 3.3 | 2.7 | EQ mid 5 → 2.5, EQ high 0 → -2 |
| 12:51 | 6.9 | 4.6 | drive tone 0.25 → 0.47, filter 1250 → 1350, cab high cut 4200 → 4600 |
| Under Control | 4.4 | 2.9 | bass 0.38 → 0.2, treble 0.5 → 0.57, mic 0.45 → 0.51 |
| You Only Live Once | 4.5 | 3.7 | bass 0.46 → 0.36, treble 0.66 → 0.83, mic 0.6 → 0.52 |
| Randy Described Eternity | 3.3 | 2.6 | drive tone 0.42 → 0.29, mic 0.45 → 0.34 |
| Sur L'Océan | 4.8 | 3.6 | bass 0.63 → 0.54, mid 0.5 → 0.6, treble 0.52 → 0.37, mic 0.5 → 0.34 |
| Protection | 2.6 | 1.7 | EQ mid -1 → 1, EQ high -4 → -2.5, mic 0.5 → 0.57 |
| My Iron Lung | 3.7 | 2.6 | bass 0.52 → 0.43, mid 0.55 → 0.61, treble 0.6 → 0.43, mic 0.6 → 0.51 (scene B shares the amp: 1.9 → 1.6) |
| Weird Fishes | 6.6 | 4.5 | bass 0.57 → 0.38, mid 0.52 → 0.65, treble 0.58 → 0.34, presence 0.45 → 0.35, mic 0.5 → 0.28 |
| Incinerate | 3.8 | 2.9 | bass 0.53 → 0.41, treble 0.62 → 0.71, EQ mid 2 → 0, EQ high 2 → 0.5 |
| Superstar | 7.6 | 5.7 | bass 0.65 → 0.55, mid 0.5 → 0.55, treble 0.4 → 0.3, presence 0.2 → 0.33, filter 1100 → 1470 |

Mean gap of these 22: 4.9 → 3.7 dB. The improvement holds when the string model is corrected differently (no correction 5.4 → 4.2, roll-off from 300 Hz 5.0 → 3.8, a 12 dB shelf at 700 Hz 5.2 → 4.0), so it does not hang on the choice of 500 Hz.

Two patterns account for most of it. The clean patches built on the scooped amp (White Gloves, Weird Fishes, Sur L'Océan, Sketch for Summer, Lady Writer) were thinner in the low mids and brighter above 2 kHz than their records. The patches made dark on purpose (12:51, Superstar, Hard To Explain, Sketch for Dawn) were darker than theirs.

Left as they were:

- **Already close** (gap under 3 dB, or the fit gained less than 0.5 dB): Boys Don't Cry, Just Like Heaven, Barely Legal, Take It Or Leave It, Heart In a Cage, Semi-Charmed Life, Losing a Whole Year, Motorcycle Drive By, Carry the Zero, Goin' Against Your Mind, Knights of Cydonia, Just, Kool Thing.
- **The tone controls could not help**: Plug in Baby (3.7), Souvenirs (4.1). What separates them from their records is not something bass, mid and treble reach.
- **Clip not trustworthy**: Ceremony (Demucs put more of the track in "other" than in "guitar"), Stockholm Syndrome and Water Of Love (the guitar stem is 10 dB under the mix), Friday I'm in Love (only 42 notes transcribed from 30 seconds of strumming).
- **Acoustic scenes**: Copperhead Road and Paranoid Android scene A measure far from their clips (7.1 and 6.5), but it is not known whether those 30 seconds are the acoustic part of the song, and the fit could not close the gap anyway. Their scene B, and scene B of Just (the octave solo), were not fitted either.

## Limits

- The corrections are relative to the bank's average voicing (see above). If the whole bank is too bright or too dark on a real guitar, this did not find it.
- The string model plays every part the same way. A record made on a neck pickup with fingers is darker than one made on a bridge pickup with a pick before any amp is involved, and some of that difference has now been put into the patch. That is one reason the fit only goes 60 % of the way.
- Both guitars of a two-guitar band are in one stem; the patch is compared with the pair.
- Nothing above 4 kHz was used: it may be the amp and speaker, or Demucs giving those highs to other stems.
- Spotify chooses which 30 seconds you get.

## Repeating it

Allow these hosts in the environment: `open.spotify.com`, `p.scdn.co`, `dl.fbaipublicfiles.com` (the Demucs model). PyTorch installs from PyPI. basic-pitch asks for TensorFlow, which is not needed: install it without its dependencies and it uses its ONNX model.

```bash
python3 -m venv venv && venv/bin/pip install demucs torchaudio soundfile scipy onnxruntime librosa pretty_midi resampy mir_eval && venv/bin/pip install --no-deps basic-pitch
```

```bash
cmake --preset dsp && cmake --build --preset dsp
```

Then, each with `venv/bin/python scripts/reference/reference.py`: `fetch`, `split`, `notes`, `calibrate`, `measure`, and `fit` for suggestions. `apply NAME ...` writes a patch's fit into `patches/factory.json`; follow it with `python3 scripts/level.py` and `gx_tests patches.golden --update`. On four CPU cores, splitting all 43 clips took about 25 minutes with other work running (13 seconds for one clip alone) and fitting them about 15. The install was done in several steps; the single line above is the equivalent and was not run in that form.

`scripts/reference/tracks.tsv` maps each patch to its Spotify track. The Spotify connector's catalog lookup found 38 of them; Guitar Town, Copperhead Road and the three Sonic Youth songs were filtered out there and their ids came from a web search.

Work files go to `ref/`, which git ignores. Keep the clips and stems out of the repo: they are copyrighted recordings.
