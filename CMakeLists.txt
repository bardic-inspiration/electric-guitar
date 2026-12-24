cmake_minimum_required(VERSION 3.22)
project(ElectricGuitar VERSION 1.0.0 LANGUAGES C CXX)

# Electric Guitar — native guitar processor.
#   gx_dsp      the whole signal path, in plain C++20 with no dependencies (src/dsp)
#   gx_tests    unit, safety, golden, fuzz and web-parity tests            (tests)
#   gx          offline tool: render, bench, level, golden, latency        (tools)
#   ElectricGuitar_Standalone / _VST3   the JUCE app and plugin            (src/app)

option(GX_BUILD_APP   "Build the JUCE standalone app and VST3 plugin (fetches JUCE)" ON)
option(GX_BUILD_TESTS "Build the tests and the offline tool" ON)
option(GX_COPY_PLUGIN "Copy the built VST3 into the system plugin folder" OFF)
set(GX_JUCE_TAG "9.0.7" CACHE STRING "JUCE version to fetch")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")   # no VC++ redistributable needed
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_library(gx_flags INTERFACE)
if(MSVC)
  target_compile_options(gx_flags INTERFACE /W4 /utf-8 /permissive- /wd4244 /wd4267 /wd4305 /wd4100)
  target_compile_definitions(gx_flags INTERFACE _USE_MATH_DEFINES NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(gx_flags INTERFACE -Wall -Wextra -Wno-unused-parameter)
endif()

add_subdirectory(src/dsp)

if(GX_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tools)
  add_subdirectory(tests)
endif()

if(GX_BUILD_APP)
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${GX_JUCE_TAG}
    GIT_SHALLOW    TRUE)
  FetchContent_MakeAvailable(JUCE)
  add_subdirectory(src/app)
endif()
