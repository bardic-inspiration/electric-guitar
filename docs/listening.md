# Listening: notes, chords and key from the guitar

The Listen page names what you play, remembers the last minute or two of it, and works out the key. `src/dsp/notes.*`, `chords.*`, `key.*` and `listener.*` do the hearing, `src/app/Listen.*` the page. `gx listen --in "... dry.wav"` prints what it hears in a recording, for example in the dry file of a take.

## How it works

1. **Signal.** The guitar as it leaves the IN module: selected input, input trim, nothing else. The audio thread copies it into a ring (1.4 s at 48 kHz) while the page is on, and does nothing when it is off. A low-priority thread reads the ring. The display's own ring was too short: 8192 samples are 43 ms at 192 kHz, and telling low strings apart takes 340.
2. **Notes**, 45 times a second. The signal is brought down to 11–16 kHz. Peaks of its spectrum are placed on a grid at the guitar's own tuning, which is estimated as it plays. Then the notes of the neck are fitted to that grid all at once, each with the overtones a plucked string has. This keeps a low E's fifth and third overtones from being taken for a B and a G#. The window starts at the last change of notes, so a new chord is not mixed with the one before. YIN gives the pitch of single notes.
3. **Chords.** Major, minor, 5, 7, m7, maj7, sus2, sus4, dim and add9 on each root are scored by which of their notes are there and which others are. A hidden Markov filter keeps the answer steady while a chord rings and lets go when the notes change. A chord that only loses notes as it dies keeps its name. A slash bass is shown when the lowest string holds another note of the chord for about 0.4 s.
4. **Key.** Three kinds of evidence are added up for each of the 24 keys: scale degrees, chords on degrees, and signs of home. Those signs are the first chord, the chord a repeated progression begins on, a seventh chord falling a fifth, long notes in a melody and where the playing stops. Evidence fades by two thirds over 40 s of playing; silence does not age it. Nothing is shown before about 4.5 s of distinct material with five different notes, nor while two unrelated keys fit about equally well.
5. **Progression.** A run of chords that repeats the run before it, two to eight chords long. C, C7 and Cadd9 count as the same chord here.

## Precedents

| Seen in | Taken |
|---|---|
| [Mixed In Key Live](https://www.musicradar.com/reviews/mixed-in-key-live-review): notes as they sound, by dominance; all candidate keys | Notes glow by how recently and how much they were played |
| [WhatChord](https://apps.apple.com/app/id6758409779): key from recent chords, with confidence | A confidence bar and the runner-up |
| [Scaler](https://www.kvraudio.com/product/scaler-3-by-scaler-music) and [Scaler Detector](https://www.kvraudio.com/product/scaler-detector-by-scaler-music): circle of fifths, scales ranked by fit | The circle, with the key's six chords framed: they lie side by side |
| [Hooktheory](https://www.hooktheory.com/blog/chordify-alternatives/): roman numerals, colour by degree | The progression as numerals. Three states, not seven colours: home, in the key, sounding |
| Chordify: chords as blocks on a time line | The strip of what was played |
| [Ableton Live 12](https://help.ableton.com/hc/articles/11425083250972): notes of the scale highlighted on the instrument | The scale on the neck |
| [Sapp's keyscapes](https://esf.ccarh.org/254-old/254_LiteraturePack1/Harmony/HarmModels4_Sapp01ICMCkeyscape.pdf): key against time | Nothing: too much to read while playing |

| Method | From |
|---|---|
| Non-negative fit of note templates | Mauch and Dixon, [Approximate note transcription for the improved identification of difficult chords](https://zenodo.org/record/1416598), 2010 |
| Chords as states of a Markov model | Sheh and Ellis, 2003; [explained here](https://audiolabs-erlangen.de/resources/MIR/FMP/C5/C5S3_ChordRec_HMM.html) |
| Pitch | YIN, de Cheveigné and Kawahara, 2002 |
| Scale degrees and chord roots in rock | Temperley and de Clercq, values from [AMADS](https://github.com/music-computing/amads/blob/main/amads/pitch/key/profiles.py). The split of the roots into major and minor chords was made by hand. Krumhansl's, Temperley's and [Albrecht and Shanahan's](https://iro.uiowa.edu/esploro/outputs/journalArticle/The-use-of-large-corpora-to/9984446432402771) profiles describe classical music and were not used |

No code was copied; the one well-known C++ chord detector ([Stark and Plumbley's](https://code.soundsoftware.ac.uk/projects/chroma_and_chord)) is GPL. Most of these sites could not be opened from where this was written. What the products show comes from search results, and the methods were written from knowledge of the papers, without rereading them.

## How well it hears

`scripts/listening.py` (`fetch`, `make`, `run`, `songs`) reproduces the first three tables.

**Sampled guitars.** Three electric guitars recorded direct, note by note (Epiphone, Hofner, Gretsch; [CC0, by Karoryfer](https://github.com/sfzinstruments)). Notes, chords in 307 voicings on every root, strummed progressions, arpeggios and melodies were built from them, slightly out of tune, with hum, hiss and missed strings. The shares are of time, from 0.25 s after each change (arpeggios: once the chord has been played).

| | Right | Same root, plainer or richer | Wrong | Silent, or fewer notes | First right after (median, 9 of 10) |
|---|---|---|---|---|---|
| Single notes, E2 to D6 | 98–100 % | | 0–0.5 % | 0–1 % | 90–105 ms, 150 ms |
| Melodies | 100 % | | 0 % | 0 % | 100 ms, 150 ms |
| Chords of ten types | 91 % | 6 % | 1.5–2 % | 0.3–1.4 % | 200–210 ms, 300 ms |
| Strummed progressions | 93–94 % | 3–5 % | 1.5–2.5 % | 0.2–0.8 % | 220–240 ms, 550–750 ms |
| Arpeggios | 94–99 % | 1–4 % | 0–0.7 % | 0.3–2.3 % | |

These figures flatter it. The templates were averaged from the same three guitars and the thresholds were set on this material, so there is no untouched test set, and notes put together by a script are tidier than a hand. The string model in the tests was not used to set the templates and is harder: 88 % right and 5 % wrong over all chord types, and only 61 % right on bare fifths, because its overtones are random.

**Key**, same guitars, 30 s each, progressions that mostly begin on the home chord. Progressions: 68 of 72 right, 2 relative, 2 a fifth off, shown after 10 s (median). Melodies alone: 50 of 72 right, 6 relative, 1 wrong, 15 undecided, shown after 15 s.

**The example songs' chords** played on the three guitars (nine songs): right in 26 of 27, after 7 to 18 s. The miss is Weird Fishes on one guitar, A major for E minor; the song is E dorian.

**The recordings themselves**, 30-second previews with the guitar split out ([reference-audio.md](reference-audio.md)): several distorted guitars at once with bleed, which is not what the page is for.

| | |
|---|---|
| Key shown | 3 of 15, all right: Just Like Heaven, 12:51, Weird Fishes |
| Undecided, the true key likeliest | 7: Friday I'm in Love, Age of Consent, Plug in Baby, Semi-Charmed Life, Guitar Town, Boys Don't Cry, Knights of Cydonia |
| Undecided, another likelier | 5: Reptilia (E minor for B minor), Copperhead Road (D minor for D), Regret, Paranoid Android, Ceremony |

The keys to compare with are from Wikipedia, Hooktheory and tab sites, except those of Boys Don't Cry, Copperhead Road, Knights of Cydonia, Paranoid Android and Ceremony, which nobody looked up. Friday I'm in Love runs a quarter tone sharp on the record and is heard as E flat.

**Played by hand.** Seven and a half minutes of someone's direct guitar, test material of two amp-modelling projects on GitHub (used here, not kept), with no answers to go with it. The comparison is with a neural transcriber, [basic-pitch](https://github.com/spotify/basic-pitch), which errs too. On three minutes of chords and fills the root was among its notes 88 % of the time and 81 % of the chord's notes were. Single notes agreed in name 80–93 % of the time over all four recordings. On fast, low, muted riffs the chord names are not to be trusted: half the roots agreed.

**Cost.** About 0.25 ms of a background thread 45 times a second: 1 to 1.5 % of one core of the 2.1 GHz Xeon this was built on, at any sample rate.

**Not tried:** GuitarSet and other annotated sets of real playing (their hosts were blocked), and a person with a guitar.

## Known limits

- Chords that change more than about four times a second are mostly missed; a chord needs some 0.2 s.
- Notes that overlap in a melody can pass for a chord.
- The relative key is the most common wrong key, as for people. Playing that never rests on its home chord cannot settle it.
- Keys are major or minor. Mixolydian and dorian songs show up as the nearest of these.
