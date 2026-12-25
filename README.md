# Electric Guitar

A guitar processor: plug in, pick a sound, play. Fifteen modules from input trim to looper, 66 patches, a tuner, a metronome and a backing band, as a **standalone app** (ASIO on Windows) and a **VST3 plugin**, built from one C++ codebase. The original browser version is still here and is described at the end.

![The panel](docs/img/panel-dark.png)

## Get it running (Windows)

You need Visual Studio 2022 with "Desktop development with C++", CMake 3.22 or newer, and Git. The build downloads JUCE 9 by itself.

```bash
build.cmd
```

That produces

- `build\src\app\ElectricGuitar_artefacts\Release\Standalone\Electric Guitar.exe`
- `build\src\app\ElectricGuitar_artefacts\Release\VST3\Electric Guitar.vst3`

`build.cmd install` also copies the VST3 into `C:\Program Files\Common Files\VST3` (run it as administrator). Every push is also built by GitHub Actions; the `electric-guitar-windows` artifact of a run holds the same two files.

On first start the app looks for an ASIO driver, prefers a Focusrite/Scarlett if it finds one, and asks for 48 kHz and a 128-sample buffer. **AUDIO** opens the device settings, **PWR** starts and stops the device, and the choice is remembered.

Linux (ALSA): `cmake --preset default && cmake --build --preset default`, with the packages `libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxi-dev libfreetype-dev libfontconfig1-dev libgl-dev`. macOS should build the same way but has not been tried.

## Playing

**Patches.** Click the patch name (or press `P`) for the browser. A patch sets every effect and its own level; input gain, master volume, tempo and the looper stay where you put them. Every patch has two scenes, **A** and **B**: where a song builds, B is the loud part, and `Tab` (or a footswitch on MIDI CC 64) switches between them; echoes and reverb tails ring out instead of being cut. **SAVE** stores what you hear in the User bank (`patches.json` in the app's data folder, same format as `patches/factory.json`).

| Bank | Patches |
|---|---|
| Essentials | Glass (A/B) · Chime (A/B) · Tweed (A/B) · Stack (A/B) · Modern (A/B) · Jazz Box · Acoustic · Twelve · Octave Fuzz · Shimmer |
| Dire Straits | Lady Writer · Water Of Love |
| Steve Earle | Guitar Town · Copperhead Road (A/B) |
| Khruangbin | White Gloves · The Number 4 · Mariella |
| New Order | Ceremony · Age of Consent · Regret |
| The Cure | Boys Don't Cry · Just Like Heaven · Friday I'm in Love |
| The Durutti Column | Sketch for Summer · Sketch for Dawn · Otis |
| The Strokes | Barely Legal · Hard To Explain · Take It Or Leave It · Reptilia · 12:51 · Under Control · Heart In a Cage · You Only Live Once |
| Third Eye Blind | Semi-Charmed Life · Losing a Whole Year · Motorcycle Drive By (A/B) |
| Built To Spill | Carry the Zero · Randy Described Eternity · Goin' Against Your Mind |
| Muse | Plug in Baby · Stockholm Syndrome · Knights of Cydonia |
| Alcest | Souvenirs · Sur L'Océan · Protection |
| Radiohead | My Iron Lung (A/B) · Just (A/B) · Weird Fishes · Paranoid Android (A/B) |
| Sonic Youth | Kool Thing · Incinerate · Superstar |
| Classic | Clean · Sparkle · Blues · Crunch · Classic Rock · High Gain · Lead · Fuzz · Funk · Surf · Ambient · Shoegaze · Dry |

All patches are levelled to the same loudness, so switching never jumps in volume; scene B of an A/B patch sits 2.5 dB above A.

**Modules**, in signal order. Click a module's name or its tag on the display to switch it on or off; the button at its top right lists its presets.

| | Module | What it does |
|---|---|---|
| IN | Input | Trim, level meter, which interface input the guitar is on (1, 2 or both) |
| NS | Noise | Gate with hysteresis and hold |
| CP | Comp | Soft-knee compressor with parallel mix |
| PT | Pitch | Pitch shifter: octaves, fifths, detune, 12-string |
| FL | Filter | Envelope- and LFO-swept filter: auto-wah, parked wah, synth sweeps |
| DR | Drive | Seven pedals: overdrive, crunch, distortion, fuzz, Rat, gated fuzz, octave fuzz |
| AMP | Amp | Six amplifiers (clean, tweed, chime, crunch, lead, jazz) with their own tone stacks, power-amp sag and presence |
| EQ | EQ | Low shelf, sweepable mid, high shelf |
| CB | Cab | Eight speaker cabinets with mic position, including a resonator and an acoustic body |
| MD | Mod | Chorus, flanger, phaser, vibrato, tremolo / pan, double-tracking |
| DL | Delay | Digital, tape, ping-pong, three-head; tempo sync |
| RV | Reverb | Room, hall, plate, spring, shimmer |
| LP | Looper | Record, play, overdub; free or locked to bars |
| OUT | Output | Volume, patch level, meters, safety limiter |
| TP | Tempo | Metronome with count-in and tap tempo |
| BD | Band | Drums and bass to play along to; has its own page |

**Knobs:** drag up or down (`Shift` for fine), mouse wheel, double-click for the default, `Alt`-click to type a value. Stepped knobs open a list when clicked.

| Key | |
|---|---|
| `Space` / `Enter` / `Backspace` | Looper: record → play → overdub / stop / clear (standalone app only; a host keeps these keys) |
| `Tab` or `B` | Scene A / B |
| `←` `→` | Previous / next patch |
| `1`–`9`, `0` | Patch 1–10 of the current bank (for USB footswitches that send number keys) |
| `P` | Patch browser |
| `R` | Start / stop recording a take |
| `T` | Tuner (mutes the output while it is up) |
| `M` | Mute |
| `K` / `.` | Metronome start-stop / tap tempo |
| `G` / `Shift+G` | Band page / play and stop the band |
| `L` | Listen page |
| `D` | Diagnostics |
| `Ctrl+S` | Save patch |

**MIDI:** program change selects a patch, CC 64 selects the scene (≥ 64 = B), CC 80 is the looper's main button, CC 81 stops it, CC 82 plays and stops the band.

## The band

**BAND** (`G`, or the `BD` tag) opens a drummer and a bass player to practise with. `Shift+G` starts and stops them from anywhere.

![The band](docs/img/band.png)

- **Styles** load a beat, a bassline, chords and a tempo in one click. Hover for what each leans on.
- **Beats** (24) and **basslines** (24) can be mixed freely; both lists run from gentle to punchy. The bass always follows the drummer's swing, so any two fit. The small figure is the tempo a beat was written for.
- **Key, major / minor, chords.** The bass is worked out from them: right thirds and sevenths, never below the open E. The display shows the chord names and the bar you are in.
- **Kit** and **Tone** swap the drums (brush, soft, dry, tight, rock, room, box, machine) and the bass (flats, finger, pick, synth, fuzz) under any pattern; AUTO is the one it was written for.
- It starts with the metronome's count-in, or on the next bar line if the metronome is running. The click is silent while the band plays unless **Click** is on. Changes take over on a bar line, after a fill; **Fills** also adds one every 4 or 8 bars. One stop for everything: `K` stops the band too.
- Patches never touch the band and guitar effects never reach it. Takes include it, like the metronome. In a host it follows the host's tempo.

Everything is synthesised, there are no samples, and nobody has listened to it yet. All beats and basslines are levelled, and together sit about 2 dB under a patch at the default volume. How it was made and measured: [docs/band.md](docs/band.md).

## Reading the panel

A radio console at midnight: brushed steel, black keys and knobs, and one lit window. Lamplight means something is live: a module that is on, a level, the trace, the knob in your hand. Red means recording, muted, clipped or failed. Everything else is set and standing still.

- **The dial.** The patches of the current bank are its stations and the needle stands at the one you hear. Click a station to go there; `1`–`9` count from the left. While the tuner is up, the dial is the tuner's.
- **The chain** under it: a bright tag over a lit bar is on. Click to switch.
- The key at the far right of the toolbar changes between midnight and daylight.

![The patch browser](docs/img/patches.png)

![By day](docs/img/panel.png)

## Listening

**LISTEN** (or `L`) names the notes and chords you play and works out the key. It is off until you press **Start listening**, and the switch is remembered. It hears the clean guitar, so no patch confuses it.

![Listen](docs/img/listen.png)

- **Now:** the note or chord, large, with its place in the key (`vi`) and its notes. Dimmed: it has stopped sounding.
- **Key:** nothing until enough has been played, about ten seconds of chords. Then the likeliest key, how sure that is, and the runner-up. What you played fades from its memory over about 40 seconds of playing; pauses cost nothing.
- **Circle of fifths:** chords light up as you play them and fade; the beads on the rim are single notes. The frame holds the six chords of the key, the bold one is home.
- **The row of chords:** a progression that repeats, as numerals, with the times round. Lit is where you are, outlined what comes next. Until something repeats it shows the chords of the key.
- **The strip** is the last half minute; **the neck** shows the key's scale, home filled, what sounds lit.

**WINDOW** puts it in a window of its own beside the panel, where the panel's keys still work. **CLEAR** makes it forget. **SET BAND**, once the key is known, puts the band in it.

It names a note about 0.1 s after you pick it and a chord about 0.2 s after you strum it. On sampled electric guitars it had single notes right 98–100 % of the time and chords 91–94 %, with 1.5–2.5 % wrong; the key was right for 68 of 72 progressions. No one has tried it with a guitar in hand. [docs/listening.md](docs/listening.md) has the method, the numbers and where it fails. `gx listen --in "... dry.wav"` does the same for a recorded take.

## Recording yourself

**REC** (or `R`) starts and stops a take. **TAKES** lists them: click one to loop your dry guitar through the current patch, so you can change patches and turn knobs while it plays; click the note to say which guitar and pickup it was. Each take is three files in `Music/Electric Guitar`:

| File | |
|---|---|
| `... dry.wav` | The guitar as the effects receive it: selected input, after the input trim, before everything else. Mono, 32-bit float |
| `... wet.wav` | What came out, metronome, band and looper included. Stereo, 24-bit. Muting the output does not silence it |
| `... .json` | Patch and scene, every setting at the start, patch changes on the way, peak level, whether the input clipped, your note |

The dry file is the one that matters for refining tones: `gx render --patch "Reptilia" --in "... dry.wav" --out out.wav` plays it through any patch, including ones that do not exist yet. Aim for a dry peak of −18 to −6 dB. A take ends by itself after 10 minutes, or when the sample rate changes.

## Latency

The point of the native version. The browser version measures 73–88 ms on a Scarlett 6i6; a native ASIO path at a 64–128 sample buffer should be under 12 ms.

- The display's **LATENCY** is what the driver reports (input + output) plus what the effects add. The effects add nothing except Drive (3 samples) and Amp (4 samples), about 0.15 ms together at 48 kHz.
- Drivers can misreport. **DIAG → Measure round trip** plays clicks and listens for them: patch an output of the interface into the guitar input with a cable and it shows the real figure, which then replaces the reported one on the display.
- **DIAG** also shows CPU load, per-module cost, dropouts reported by the driver, blocks that overran, and the session log. **Copy report** puts all of it on the clipboard.

Processing cost where it was built (one core of a 2.1 GHz Xeon, 64-sample blocks at 48 kHz): 3.3 % of a block on average across all patches, 5.9 % for the heaviest. `docs/bench.json` has the numbers per patch and per module; `gx bench` reproduces them on your machine.

## What has been verified, and what has not

Verified here, on Linux:

- 95 tests pass: the building blocks, each module, the band (timing, tuning, levels), note, chord and key detection, recording (a dry take replayed through its patch gives the recorded sound), engine invariants (limiter ceiling, identical output at any buffer size, click-free bypass, random knob-twisting, recovery from garbage input), every patch for safety and loudness, golden fingerprints of every patch, and sample-level parity with the web version's worklets (gate, compressor, limiter, envelope filter, modulation) run under Node.
- The standalone app starts, draws every page in both themes, and passes its own `--selftest` (every patch and scene through the audio path, every shortcut, save / reload / delete of a user patch, state round trip).
- The VST3 passes [pluginval](https://github.com/Tracktion/pluginval) at strictness 10.

Not verified:

- **Nobody has listened to it.** The tones were voiced by measurement (frequency responses, harmonic content, loudness, decay times) against descriptions of the songs, not by ear. The 43 song patches were then measured against 30-second clips of the recordings, each playing a transcription of the guitar part, and 22 had their tone controls moved towards the record; [docs/reference-audio.md](docs/reference-audio.md) has the method, the numbers and what it cannot tell. Expect to adjust to taste; the patches are a starting point for each song, not a capture of it.
- **Windows on real hardware.** It was written on Linux. CI builds it with MSVC on Windows and runs the tests, the benchmark, the app's `--selftest` and pluginval there, but nobody has run it with an audio interface: ASIO, the Scarlett auto-pick and the 12 ms target are untested.
- Web parity for Drive, EQ, Cab, Delay and Reverb is by formula rather than by test, because the web version uses the browser's own nodes there. Amp, Pitch, Looper, shimmer and the extra drive modes are new and have no web counterpart. The reverb is algorithmic (a feedback delay network), not the convolution the plan suggested; the cabinets are filter models, not impulse responses.
- No installer.

## Building and testing

```bash
scripts/check.sh
```

(`check.cmd` on Windows.) Builds the DSP core without JUCE, runs every test, checks patch loudness and runs the benchmark. The same runs in CI on Linux and Windows.

| | |
|---|---|
| `cmake --preset dsp` | DSP core, tests and the `gx` tool only; no JUCE, builds in under a minute |
| `cmake --preset default` | Everything, including the app and the plugin |
| `gx info` | Modules, parameters, presets, patches |
| `gx render --patch "Reptilia" --in di.wav --out out.wav` | Run a recording (or a built-in test phrase, or with `--notes` a transcribed part) through a patch |
| `gx show --patch "Reptilia"` | Every value a patch sets, presets resolved |
| `scripts/reference/reference.py` | Measure the song patches against the recordings (see [docs/reference-audio.md](docs/reference-audio.md)) |
| `gx bench` | Cost per patch and per module |
| `gx band --style "Garage" --key A --out band.wav` | The band on its own, or under a patch with `--patch`; `--calibrate` levels it after a change to `src/dsp/band` |
| `gx level` | Loudness of every patch; `scripts/level.py` writes the trims back into `patches/factory.json` |
| `gx_tests patches.golden --update` | Accept the current sound as the new reference after a deliberate change |
| `"Electric Guitar" --selftest` | Drive the whole app without a sound card |
| `"Electric Guitar" --screenshot panel.png --patch "Glass"` | Render the panel to a file; `--view browser` for a page, `--light`, `--scale 1` |

```
src/dsp/            the whole signal path: plain C++20, no dependencies
  core/             filters, oversampling, waveshapers, delay lines, tone stack, pitch shifter, limiter
  modules/*.cpp     one file per module; the build picks them up by name
  engine.*          chain, bypass crossfades, limiter, metering, CPU accounting, latency probe
  band/             the backing band: patterns, drum and bass synthesis
  recorder.*        takes: lock-free ring and the thread that writes the files
  patches.*         patch format and bank;  tuner.*  YIN;  log.*  lock-free logger
src/app/            JUCE: Processor (plugin), Editor and widgets (panel), Takes (recordings), Standalone (device handling)
patches/factory.json  the factory bank, embedded at build time
tests/              unit, safety, golden, fuzz and web-parity tests
tools/gx.cpp        the offline tool
```

**Adding a module:** create `src/dsp/modules/name.cpp` implementing `gx::Module` (see `module.h`) and re-run CMake. It gets a slot in the chain at its `order`, host parameters, a card on the panel, presets, bypass and patch support.

**Adding patches:** edit `patches/factory.json` (format at the top of `src/dsp/patches.h`), try it with `gx render --bank patches/factory.json --patch "Name"`, then `python3 scripts/level.py` and `gx_tests patches.golden --update`.

## Licences

- **JUCE 9** is dual-licensed: AGPLv3 or a commercial JUCE licence. Building and playing this yourself is fine either way. If you distribute the app or plugin, you must either comply with the AGPLv3 (which means publishing the source under it) or hold a commercial JUCE licence.
- The **ASIO SDK** bundled with JUCE is under the Steinberg ASIO licence or GPLv3; the same applies to distributing a build with ASIO enabled. "ASIO" is a trademark of Steinberg.
- **Barlow Semi Condensed** (the panel's typeface, in `assets/fonts`) is under the SIL Open Font License.

---

## The web version

Guitar in → effects → speakers, in Chrome or Edge. No build step, no dependencies.

### Start

1. Double-click **`start.cmd`**. It serves this folder on `http://localhost:8137` through `serve.py`, with caching off so updated files always load, and opens it. Chrome remembers the mic permission there.
2. Press **PWR** and allow microphone access.
3. The input picks itself: a device you just plugged in, otherwise the last one you used, otherwise anything that looks like an audio interface. **CH 1 / 2 / 1+2** chooses which interface input your guitar is on. The small dots show which channels have signal, and if the selected channel is silent while the other is being played, it switches for you.
4. Pick a **PATCH**, or switch individual modules on with their round buttons.

Use an audio interface plus headphones or monitors. A laptop mic into laptop speakers will feed back.

### Latency in the browser

Browsers can't use ASIO, so most of the delay comes from Windows and the browser's audio buffers, not from the effects. `LAT` on the display is an estimate. The footer breaks it down: buffer mode, output, input and effects (`MIN · OUT 7.0 + IN 10.0 + FX 0.1 MS`). The browser's internal input buffering isn't reported, so the real figure is a little higher.

What the app does:
- **BUF selector:** MIN asks for the smallest buffer your device allows. LOW is the browser default. Switch to SAFE if you hear crackles. Changing it rebuilds the audio engine in about a second; the input stays open and the metronome keeps going.
- **Native rate:** the audio engine is created directly on the chosen output device, so it runs at that device's own sample rate and nothing is resampled on the way out.
- **Effects add almost nothing.** Every effect except Drive and Vibrato adds zero delay. Drive uses its own clipper (2× oversampling, IIR half-band filters, antiderivative anti-aliasing) at about 0.07 ms instead of the browser's 4× waveshaper at 4 ms; it also aliases less. Vibrato averages 1–3 ms, which is inherent to the effect. The browser's compressor node isn't used because it adds a 6 ms look-ahead.
- **Rate warning:** if the input and output run at different sample rates, the display warns you, because the browser has to resample and buffer the input.

What you can do:
- **Use one device for both directions.** Pick your interface for both IN and OUT, so one clock drives both sides. Plug your speakers into the interface.
- **Match sample rates.** Set the interface to the same rate, ideally 48 kHz, for both playback and recording. On Windows that's in Sound settings → device → Properties → Advanced.
- **Shrink the interface buffer.** Lower the buffer size in your interface's control panel. On many interfaces, Focusrite included, the Windows (WDM) buffer follows that setting.
- **Avoid Bluetooth output,** which adds 100 ms or more.
- **Keep it quiet.** Close other audio apps and keep the GX-01 tab in the foreground.

### Panel

| # | Module | What it does |
|---|--------|--------------|
| 00 | IN | Input trim, level meter (aim for peaks in the shaded −18…−6 dB zone), clip LED, tuner |
| 01 | NOISE | Noise gate with hysteresis and hold |
| 02 | COMP | Soft-knee compressor with parallel mix |
| 03 | FILTER | Envelope/LFO swept filter: auto-wah, synth sweeps |
| 04 | DRIVE | OD / crunch / distortion / fuzz, anti-aliased low-latency clipper, level-compensated |
| 05 | EQ | Low shelf, sweepable mid, high shelf |
| 06 | CAB | Speaker cabinet + mic simulation. Keep it on whenever you use drive |
| 07 | MOD | Chorus, flanger, phaser, vibrato, tremolo / auto-pan |
| 08 | DELAY | Digital / tape / ping-pong, tempo sync, echoes keep ringing after bypass |
| 09 | REVERB | Room / hall / plate / spring, reverb tail keeps ringing after bypass |
| 10 | TEMPO | BPM, beats per bar, count-in (off / 1 / 2 bars), click level, tap, play |
| 11 | OUT | Volume, meters, limiter LED, mute |

Set **CLICK** to 0 to hear only the count-in.

**Keys:**
- `Space`: metronome play / stop
- `T`: tap tempo
- `M` / `Esc`: mute
- `1`–`9`, `0`: toggle FX modules in chain order. This works with USB footswitches that send number keys.

**Knobs:** drag up or down (`Shift` for fine control). Click a knob, then use the mouse wheel or arrow keys. Double-click resets it.

### Code layout

```
index.html            frame markup + script tags
css/gx.css            design tokens and components (shared language with MK-01)
js/core/gx.js         namespace, param model, formatting, events, registry, storage
js/core/ui.js         knob, cells, meters, canvas helpers
js/core/engine.js     AudioContext, worklets, input stage, chain slots, limiter, taps
js/core/devices.js    device list, auto-selection, getUserMedia
js/core/transport.js  tempo clock, count-in, tap
js/core/tuner.js      pitch detection
js/modules/*.js       one file per module
js/patches.js         whole-rig presets
js/app.js             the frame: cards, state, presets, power, keys, display, render loop
start.cmd, serve.py   local no-cache server + launcher
```

Classic `<script>` tags rather than ES modules, so the page could also run from `file://`. That path hasn't been tested; `start.cmd` is the tested way in.

### Adding a module

Create `js/modules/name.js`, add a `<script>` tag before `js/patches.js`, and you're done. The frame builds the card, knobs, preset menu and bypass button, wires it into the chain at `order`, and handles saving.

```js
GX.module({
  id: 'octave', name: 'Octave', tag: 'OC', order: 45,   // chain position: after DRIVE (40), before EQ (50)
  kind: 'fx',                                           // 'in' | 'fx' | 'out' | 'panel' (UI only, no chain slot)
  params: {                                             // real units; knobs map them for you
    mix:  { l: 'Mix', min: 0, max: 1, def: .5, unit: '%' },
    mode: { l: 'Mode', opts: ['UP', 'DOWN'], def: 0 },
    // optional: scale: 'log', step, f(v, all) formatter, lab(all) dynamic label, dim(all) grey-out
  },
  presets: [{ name: 'Subtle', v: { mix: .3 } }],        // missing keys fall back to defaults
  worklet: function () { /* optional, self-contained: class … extends AudioWorkletProcessor; registerProcessor(…) */ },
  create(a) {                                           // a = { ctx, gain, bq, shaper, worklet, glide, analyser, on, taps, aux }
    const input = a.gain(), output = a.gain();
    input.connect(output);
    return {
      input, output,
      set(v, key) { /* push values to nodes; key is undefined for a full update */ },
      // enable(on) { … }  optional: handle bypass yourself (e.g. to let tails ring out)
    };
  },
  vis: { live: false, draw(g, W, H, rt) { /* canvas; rt = { v, inst, live, on, C (colors), d (dpr), E, now } */ } },
  // cells(ui) → [elements]   extra controls after the knobs
  // tick(rt)                 per-frame updates (meters, LEDs)
  // change(v, key)           non-audio side effects, runs even while powered off
  // keys: { KeyX: fn }       keyboard shortcuts
});
```

Shared services:
- `GX.transport` exposes `bpm`, `beats`, `start/stop/tap`.
- `GX.on('tempo' | 'beat:schedule' | 'transport', fn)` delivers tempo changes, scheduled beats with their audio time, and start/stop. A looper or recorder can hook into the count-in through these.
- `GX.app.setParam(id, key, value)` sets a parameter on any module.
- Subscribe from `create()` with `a.on(type, fn)` rather than `GX.on`. The engine drops those subscriptions when it rebuilds.
- An instance can report `latency` (seconds, or a getter); it's added to the footer figure while the module is on.

Patches in `js/patches.js` are named lists of `moduleId: 'Preset'` or `moduleId: ['Preset', { overrides }]`. Modules a patch doesn't list are switched off.
#   e l e c t r i c - g u i t a r 
 
 
