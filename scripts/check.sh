#!/usr/bin/env bash
# Builds the DSP core and runs every test, the loudness check and the benchmark. No JUCE needed.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake --preset dsp
cmake --build --preset dsp -j "$(nproc 2>/dev/null || echo 4)"
ctest --preset dsp
python3 scripts/level.py --check
./build-dsp/tools/gx bench --seconds 4
