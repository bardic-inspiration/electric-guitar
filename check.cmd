@echo off
rem Builds the DSP core and runs every test and the benchmark. No JUCE needed.
setlocal
cd /d "%~dp0"
cmake --preset dsp || exit /b 1
cmake --build --preset dsp --parallel || exit /b 1
ctest --preset dsp || exit /b 1
build-dsp\tools\Release\gx.exe bench --seconds 4
