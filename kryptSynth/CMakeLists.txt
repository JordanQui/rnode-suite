cmake_minimum_required(VERSION 3.22)
project(KryptSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# JUCE is shared with evoPlugin / metaSynth / granuSynth (same version, no
# second copy on disk). Override with -DKRYPT_LIBS=...
set(KRYPT_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs" CACHE PATH "folder holding JUCE/")
if(NOT EXISTS "${KRYPT_LIBS}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${KRYPT_LIBS} (set -DKRYPT_LIBS=/path/to/libs)")
endif()

# sample database opened by default (can be changed in the plug-in, remembered)
set(KRYPT_SAMPLE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/samples" CACHE PATH "default sample folder")

add_subdirectory(${KRYPT_LIBS}/JUCE ${CMAKE_BINARY_DIR}/JUCE)

add_library(kryptdsp INTERFACE)
target_include_directories(kryptdsp INTERFACE src)

set(KRYPT_DSP
    src/dsp/Params.cpp
    src/dsp/SampleData.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Presets.cpp)

set(KRYPT_APP
    src/SampleLibrary.cpp
    src/PresetManager.cpp
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/KryptUi.cpp
    src/ui/SampleBrowser.cpp
    src/ui/PadGrid.cpp
    src/ui/PadWave.cpp
    src/ui/ValueDisplay.cpp)

set(KRYPT_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    KRYPT_DEFAULT_SAMPLE_DIR="${KRYPT_SAMPLE_DIR}")

# ---------------------------------------------------------------------------
juce_add_plugin(KryptSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Kry1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "KryptSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Drum Sampler)

target_sources(KryptSynth PRIVATE ${KRYPT_APP} ${KRYPT_DSP})
target_compile_definitions(KryptSynth PUBLIC ${KRYPT_DEFS})
target_link_libraries(KryptSynth
    PRIVATE
        kryptdsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# console tools (no host needed)
function(krypt_tool name source)
  juce_add_console_app(${name} PRODUCT_NAME "${name}")
  target_sources(${name} PRIVATE ${source} ${KRYPT_APP} ${KRYPT_DSP})
  target_compile_definitions(${name} PRIVATE JucePlugin_Name="KryptSynth" JUCE_MODAL_LOOPS_PERMITTED=1 ${KRYPT_DEFS})
  target_link_libraries(${name} PRIVATE kryptdsp juce::juce_audio_utils juce::juce_dsp
      juce::juce_recommended_config_flags)
endfunction()

# DSP / pads / presets / state self test
krypt_tool(krypt_test tools/kryptest.cpp)
# Offline renderer: factory kits played by MIDI notes -> WAV, CPU
krypt_tool(krypt_render tools/render.cpp)
# Editor snapshot (PNG)
krypt_tool(krypt_snapshot tools/snapshot.cpp)

# Loads the built VST3 like a host (parameters, programs, audio, state, editor)
juce_add_console_app(krypt_hosttest PRODUCT_NAME "krypt_hosttest")
target_sources(krypt_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(krypt_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0)
target_link_libraries(krypt_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)
