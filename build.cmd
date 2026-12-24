@echo off
rem Builds the app and the VST3 (Release). Needs Visual Studio 2022 with C++ and CMake 3.22+.
rem   build.cmd          build
rem   build.cmd install  build, then copy the VST3 to %CommonProgramFiles%\VST3 (run as administrator)
setlocal
cd /d "%~dp0"
set EXTRA=
if /i "%1"=="install" set EXTRA=-DGX_COPY_PLUGIN=ON
cmake --preset default %EXTRA% || exit /b 1
cmake --build --preset default --parallel || exit /b 1
echo.
echo   App:  build\src\app\ElectricGuitar_artefacts\Release\Standalone\Electric Guitar.exe
echo   VST3: build\src\app\ElectricGuitar_artefacts\Release\VST3\Electric Guitar.vst3
