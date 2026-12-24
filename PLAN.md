# Electric Guitar · plan: port to JUCE (C++)

## The problem

The browser version (this folder) has about 73–88 ms of latency. Footer reading on a Scarlett 6i6:

    MIN · OUT 73.0 (10.0 BUF + 63.0 DEV) + IN 10.0 + FX 0.1 MS · 44.1 KHZ

- The effects are not the cause. FX adds about 0.1 ms, and the render buffer is 10 ms.
- About 63 ms is the output-device figure Chrome and Edge report for their Windows audio path. About 10 ms of input is reported, and the real input figure is higher because the browser doesn't report its capture buffering.
- Neither browser can use ASIO or exclusive-mode audio. Ableton on the same interface, and the interface's direct monitoring, sit around 10 ms.
- Changing the Focusrite buffer size, the sample rate and the output entry made no difference, and Edge matched Chrome. Firefox was not tested.

Conclusion: the ceiling is the browser, so the fix is a native audio path.

## Direction

Rewrite the engine in **JUCE (C++)** as two targets from one codebase:

1. **Standalone app** using the ASIO driver for the Focusrite. Target is under 12 ms round trip at a 64–128 sample buffer.
2. **VST3 plugin**, so the rig also loads in Ableton.

The browser version stays in this folder as the reference implementation until the port reaches parity. Keep its modular idea: every effect is a self-contained module behind one interface, so adding one is a single new file.

## What carries over from the web version

- Signal chain and order: IN → noise → comp → filter → drive → EQ → cab → mod → delay → reverb → OUT → limiter.
- Parameter names, ranges and units, taken from each `js/modules/*.js`.
- The 13 patches in `js/patches.js`, converted to data (JSON) so both versions can read them.
- The algorithms in the AudioWorklet modules: noise gate, compressor, filter, drive (2x polyphase IIR half-band oversampler, antiderivative anti-aliasing), modulation, limiter.
- The tuner (YIN pitch detection in `js/core/tuner.js`).
- Look and feel: warm grey panel, orange accent, mono labels.

## What needs new work

- Reverb, cab and delay use browser nodes (convolver, delay, biquad). Replace them with JUCE `dsp::Convolution`, delay lines and IIR filters.
- Device and channel selection, replacing `devices.js`.
- UI, rebuilt with JUCE components in the same style.
- Metronome and tempo module.

## Architecture

- `Module` base class: `prepare(spec)`, `process(buffer)`, `latencySamples()`, a parameter list. Matches the web `GX.module` contract.
- Parameters in `AudioProcessorValueTreeState`, with smoothing to avoid zipper noise.
- Audio thread rules: no allocation, locks, logging calls or file I/O inside `processBlock`.
- Core DSP lives in a library with no UI dependency, so tests and the benchmark can link it directly.

## Features to build in

### Tests

- **Unit tests per module** (JUCE `UnitTest` or Catch2). Check known input and output behaviour:
  - Gate opens and closes at threshold, with hold and hysteresis.
  - Compressor gain reduction matches the formula.
  - EQ and filter magnitude response at known frequencies.
  - Drive: output is bounded, and aliasing stays below a set level on a high sine sweep.
  - Reverb and delay tails decay.
- **Golden-file regression.** Run fixed test signals through each patch and compare against stored output within a tolerance. This catches accidental sound changes.
- **Parity tests against the web version.** Render the same input through the JS modules and the C++ modules and compare.
- **Safety invariants.** No NaN or Inf and no denormal stalls, and the limiter ceiling holds, across every module and patch, including silence and full-scale input.
- **Parameter fuzzing.** Random parameter changes mid-stream must not click, crash or blow up.
- Run all of it from one command and in CI.

### Optimization metrics

- **Latency report** in the UI and the log: input buffer, output buffer, driver-reported figures, module latency, and the total. Compare with the **measured loopback round trip**, since driver-reported figures can be wrong.
- **Loopback measurement tool.** Play an impulse out, record it back through a cable, and report the real round-trip time in ms.
- **CPU load**: per-module cost in microseconds per block, and total as a percentage of the block's time budget. Show a live meter in the UI.
- **Offline benchmark** that renders N seconds of audio per patch and reports realtime factor, so changes can be compared build to build.
- **Dropout counter**: xruns, plus worst-case block time and its patch.
- Track these numbers over time in a small results file so regressions are visible.

### Logging

- **Lock-free logging from the audio thread.** The audio thread pushes fixed-size events into a ring buffer, and a background thread writes them out.
- **Levels**: error, warn, info, debug, trace, switchable at runtime.
- **Structured session log** written to a file: device and driver chosen, sample rate, buffer size, latency figures, patch changes, xruns, errors.
- **Log rotation** so files stay small.
- A **diagnostics panel or export** in the app so a latency report can be shared in one click.

## Milestones

1. **Skeleton.** JUCE project (CMake), standalone target with ASIO, plus the VST3 target. Audio passes IN to OUT. Measure raw latency right away, so the port is proven worthwhile before more work.
2. **Test, metrics and logging foundation.** Test harness, loopback tool, log ring buffer, CPU meter.
3. **Core modules.** Port IN, OUT, limiter, noise, comp, EQ, filter, with tests.
4. **Drive and cab.** Oversampling, anti-aliasing and the cabinet simulation, tuned to match the web version.
5. **Time-based effects.** Mod, delay, reverb, then tempo and metronome.
6. **Patches and UI.** Load the existing patches, build the panel UI in the existing style.
7. **Polish.** Tuner, device auto-pick, footswitch keys, installer.

## Success criteria

- Measured round-trip latency under 12 ms in the standalone app on the Scarlett 6i6.
- All patches play with no dropouts at a 128 sample buffer.
- The test suite and benchmark run from one command.

## Open decisions

- C++ standard and build: CMake with JUCE via FetchContent, C++20.
- JUCE licence: personal use is fine under the free tier, but check the terms before sharing the plugin.
- ASIO SDK: JUCE needs Steinberg's ASIO SDK headers at build time, downloaded separately under Steinberg's licence. At runtime the app talks to the Focusrite ASIO driver you already have.
- Whether to keep the web UI as a second front end sharing patch data.
