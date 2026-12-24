# Electric Guitar

Guitar in → effects → speakers, in Chrome or Edge. No build step, no dependencies.

## Start

1. Double-click **`start.cmd`**. It serves this folder on `http://localhost:8137` through `serve.py`, with caching off so updated files always load, and opens it. Chrome remembers the mic permission there.
2. Press **PWR** and allow microphone access.
3. The input picks itself: a device you just plugged in, otherwise the last one you used, otherwise anything that looks like an audio interface. **CH 1 / 2 / 1+2** chooses which interface input your guitar is on. The small dots show which channels have signal, and if the selected channel is silent while the other is being played, it switches for you.
4. Pick a **PATCH**, or switch individual modules on with their round buttons.

Use an audio interface plus headphones or monitors. A laptop mic into laptop speakers will feed back.

## Latency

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

## Panel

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

## Code layout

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

## Adding a module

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
 
 
