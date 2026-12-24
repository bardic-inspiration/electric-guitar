# Reference audio: measuring the songs the patches are named after

Findings from a test on 24 December 2026. The aim was to give Claude, which has no audio input, something objective to compare a patch against. It works: download a preview, split out the guitar with Demucs, measure the stem.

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

## Using it on a patch

- Good for: midrange balance and, more loosely, compression.
- Not good for: treble, exact amp settings, or how the patch feels to play. That still needs ears.
- A comparison is only approximate unless both sides play the same part. A recording of the riff through the patch would make it much stronger.

Not done yet: no patch has been measured against a stem, no patch was changed, and Reptilia is the only song split so far.

## Repeating it

Allow these hosts in the environment: `open.spotify.com`, `p.scdn.co`, `dl.fbaipublicfiles.com` (the Demucs model). PyTorch installs from PyPI; `download.pytorch.org` redirects to a host that is blocked, so it does not help.

```bash
python3 -m venv venv && venv/bin/pip install demucs
```

```bash
curl -s https://open.spotify.com/embed/track/57Xjny5yNzAcsxnusKmAfA | grep -oE 'https://p\.scdn\.co/mp3-preview/[A-Za-z0-9?=&_-]+' | head -1
```

Download that link as `reptilia.mp3`, then:

```bash
ffmpeg -i reptilia.mp3 -ar 44100 -ac 2 reptilia.wav
```

```bash
venv/bin/python -m demucs -n htdemucs_6s -d cpu --shifts 0 -o stems reptilia.wav
```

The test installed the packages one by one and loaded the model from a downloaded copy with `--repo`. The install and split commands above are the simpler equivalents and were not run in exactly that form.

The band figures come from the average power spectrum of the mono sum (4096-sample Hann window, half overlap). Keep the clips and stems out of the repo: they are copyrighted recordings.
