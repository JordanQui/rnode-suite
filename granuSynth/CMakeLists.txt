cmake_minimum_required(VERSION 3.22)
project(GranuSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# JUCE, Mutable Instruments and madronalib are shared with evoPlugin / metaSynth
# (same versions, no second copy on disk). Override with -DGRANU_LIBS=...
set(GRANU_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs" CACHE PATH "folder holding JUCE/ and madronalib/")
if(NOT EXISTS "${GRANU_LIBS}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${GRANU_LIBS} (set -DGRANU_LIBS=/path/to/libs)")
endif()

# sample database opened by default (can be changed in the plug-in, remembered)
set(GRANU_SAMPLE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/samples" CACHE PATH "default sample folder")

add_subdirectory(${GRANU_LIBS}/JUCE ${CMAKE_BINARY_DIR}/JUCE)

add_library(granudsp INTERFACE)
target_include_directories(granudsp INTERFACE src)
target_include_directories(granudsp SYSTEM INTERFACE ${GRANU_LIBS}/madronalib/external/tuning-library)

# MTS-ESP client (madronalib wrapper of ODDSound's client), as in evoPlugin
add_library(granumts STATIC
    ${GRANU_LIBS}/madronalib/source/app/MLMTSClient.cpp
    ${GRANU_LIBS}/madronalib/external/mts-esp/libMTSClient.cpp)
target_include_directories(granumts SYSTEM PUBLIC
    ${GRANU_LIBS}/madronalib/source/app
    ${GRANU_LIBS}/madronalib/external/mts-esp)
target_compile_options(granumts PRIVATE -w)
set_target_properties(granumts PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(GRANU_DSP
    src/dsp/Params.cpp
    src/dsp/Tuning.cpp
    src/dsp/SampleData.cpp
    src/dsp/FftD.cpp
    src/dsp/Spectral.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Presets.cpp)

set(GRANU_APP
    src/SampleLibrary.cpp
    src/PresetManager.cpp
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/GranuUi.cpp
    src/ui/WaveformView.cpp
    src/ui/SampleBrowser.cpp
    src/ui/ModMatrixView.cpp
    src/ui/TuningPanel.cpp)

set(GRANU_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    GRANU_DEFAULT_SAMPLE_DIR="${GRANU_SAMPLE_DIR}")

# ---------------------------------------------------------------------------
juce_add_plugin(GranuSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Grn1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "GranuSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Sampler)

target_sources(GranuSynth PRIVATE ${GRANU_APP} ${GRANU_DSP})
target_compile_definitions(GranuSynth PUBLIC ${GRANU_DEFS})
target_link_libraries(GranuSynth
    PRIVATE
        granudsp
        granumts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# console tools (no host needed)
function(granu_tool name source)
  juce_add_console_app(${name} PRODUCT_NAME "${name}")
  target_sources(${name} PRIVATE ${source} ${GRANU_APP} ${GRANU_DSP})
  target_compile_definitions(${name} PRIVATE JucePlugin_Name="GranuSynth" ${GRANU_DEFS})
  target_link_libraries(${name} PRIVATE granudsp granumts juce::juce_audio_utils juce::juce_dsp
      juce::juce_recommended_config_flags)
endfunction()

# DSP / MIDI / MPE / matrix / presets / sample database self test
granu_tool(granu_test tools/granutest.cpp)
# Offline renderer: factory programs on a sample of the database -> WAV, CPU
granu_tool(granu_render tools/render.cpp)
# Analog warmth bench (CPU, bit-exact checksums)
granu_tool(granu_warmbench tools/warmbench.cpp)
# Editor snapshot (PNG)
granu_tool(granu_snapshot tools/snapshot.cpp)

# Loads the built VST3 like a host (parameters, programs, audio, state, editor)
juce_add_console_app(granu_hosttest PRODUCT_NAME "granu_hosttest")
target_sources(granu_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(granu_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0 GRANU_DEFAULT_SAMPLE_DIR="${GRANU_SAMPLE_DIR}")
target_link_libraries(granu_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)
