# The JUCE layer: one AudioProcessor around gx_dsp, built as a standalone app and a VST3.

juce_add_plugin(ElectricGuitar
  PRODUCT_NAME "Electric Guitar"
  COMPANY_NAME "GX"
  BUNDLE_ID "audio.gx.electricguitar"
  PLUGIN_MANUFACTURER_CODE Gxgx
  PLUGIN_CODE Egtr
  FORMATS Standalone VST3
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  VST3_CATEGORIES Fx Distortion Reverb
  COPY_PLUGIN_AFTER_BUILD ${GX_COPY_PLUGIN})

juce_add_binary_data(gx_assets
  NAMESPACE gxassets
  HEADER_NAME "Assets.h"
  SOURCES
    ${CMAKE_SOURCE_DIR}/assets/fonts/BarlowSemiCondensed-Medium.ttf
    ${CMAKE_SOURCE_DIR}/assets/fonts/BarlowSemiCondensed-SemiBold.ttf)

target_sources(ElectricGuitar PRIVATE
  Processor.cpp
  Editor.cpp
  Theme.cpp
  Widgets.cpp
  ModuleCard.cpp
  Lcd.cpp
  Overlays.cpp
  Takes.cpp
  Band.cpp
  Listen.cpp
  Standalone.cpp)

target_compile_definitions(ElectricGuitar PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0
  JUCE_REPORT_APP_USAGE=0
  JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
  JUCE_ASIO=1                       # JUCE 9 ships the ASIO SDK; only used on Windows
  JUCE_WASAPI=1
  JUCE_DIRECTSOUND=0
  JUCE_ALSA=1
  JUCE_JACK=0
  GX_VERSION="${PROJECT_VERSION}")

target_link_libraries(ElectricGuitar
  PRIVATE
    gx_dsp
    gx_flags
    gx_assets
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_gui_extra
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)
