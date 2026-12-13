cmake_minimum_required(VERSION 3.22)
project(PpgSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# JUCE and madronalib are shared with evoPlugin / granuSynth / metaSynth (same
# versions, no second copy on disk). A local libs/ folder wins, otherwise
# evoPlugin's copy is used. Override with -DPPG_LIBS=...
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(PPG_LIBS "${_default_libs}" CACHE PATH "folder holding JUCE/ and madronalib/")
get_filename_component(PPG_LIBS "${PPG_LIBS}" ABSOLUTE)
if(NOT EXISTS "${PPG_LIBS}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${PPG_LIBS} (set -DPPG_LIBS=/path/to/libs)")
endif()

add_subdirectory(${PPG_LIBS}/JUCE ${CMAKE_BINARY_DIR}/JUCE)

add_library(ppgdsp INTERFACE)
target_include_directories(ppgdsp INTERFACE src)
target_include_directories(ppgdsp SYSTEM INTERFACE ${PPG_LIBS}/madronalib/external/tuning-library)

# MTS-ESP client (madronalib wrapper of ODDSound's client), as in evoPlugin
add_library(ppgmts STATIC
    ${PPG_LIBS}/madronalib/source/app/MLMTSClient.cpp
    ${PPG_LIBS}/madronalib/external/mts-esp/libMTSClient.cpp)
target_include_directories(ppgmts SYSTEM PUBLIC
    ${PPG_LIBS}/madronalib/source/app
    ${PPG_LIBS}/madronalib/external/mts-esp)
target_compile_options(ppgmts PRIVATE -w)
set_target_properties(ppgmts PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(PPG_DSP
    src/dsp/Params.cpp
    src/dsp/Tuning.cpp
    src/dsp/Wavetables.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Presets.cpp)

set(PPG_APP
    src/PresetManager.cpp
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/PpgUi.cpp
    src/ui/WaveView.cpp
    src/ui/ModMatrixView.cpp
    src/ui/TuningPanel.cpp)

set(PPG_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# ---------------------------------------------------------------------------
juce_add_plugin(PpgSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Ppg1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "PpgSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth)

target_sources(PpgSynth PRIVATE ${PPG_APP} ${PPG_DSP})
target_compile_definitions(PpgSynth PUBLIC ${PPG_DEFS})
target_link_libraries(PpgSynth
    PRIVATE
        ppgdsp
        ppgmts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# console tools (no host needed)
function(ppg_tool name source)
  juce_add_console_app(${name} PRODUCT_NAME "${name}")
  target_sources(${name} PRIVATE ${source} ${PPG_APP} ${PPG_DSP})
  target_compile_definitions(${name} PRIVATE JucePlugin_Name="PpgSynth" ${PPG_DEFS})
  target_link_libraries(${name} PRIVATE ppgdsp ppgmts juce::juce_audio_utils juce::juce_dsp
      juce::juce_recommended_config_flags)
endfunction()

# DSP / wavetables / MIDI / MPE / arpeggiator / matrix / presets / state self test
ppg_tool(ppg_test tools/ppgtest.cpp)
# Analog warmth bench (CPU, bit-exact checksums)
ppg_tool(ppg_warmbench tools/warmbench.cpp)
target_compile_definitions(ppg_test PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
# Offline renderer: factory programs -> WAV, levels, CPU
ppg_tool(ppg_render tools/render.cpp)
# Editor snapshot (PNG)
ppg_tool(ppg_snapshot tools/snapshot.cpp)

# Loads the built VST3 like a host (parameters, programs, audio, state, editor)
juce_add_console_app(ppg_hosttest PRODUCT_NAME "ppg_hosttest")
target_sources(ppg_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(ppg_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0)
target_link_libraries(ppg_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)
