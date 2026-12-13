cmake_minimum_required(VERSION 3.22)
project(MetaSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# JUCE and madronalib (tuning, MTS-ESP) are shared with evoPlugin
# (same versions, no second copy on disk). Override with -DMETA_LIBS=...
set(META_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs" CACHE PATH "folder holding JUCE/ and madronalib/")
if(NOT EXISTS "${META_LIBS}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${META_LIBS} (set -DMETA_LIBS=/path/to/libs)")
endif()

add_subdirectory(${META_LIBS}/JUCE ${CMAKE_BINARY_DIR}/JUCE)

# DSP: our own sources + the Scala tuning library (header only)
add_library(metadsp INTERFACE)
target_include_directories(metadsp INTERFACE src)
target_include_directories(metadsp SYSTEM INTERFACE ${META_LIBS}/madronalib/external/tuning-library)
target_compile_definitions(metadsp INTERFACE TEST=1)

# MTS-ESP client (madronalib wrapper of ODDSound's client), as in evoPlugin
add_library(metamts STATIC
    ${META_LIBS}/madronalib/source/app/MLMTSClient.cpp
    ${META_LIBS}/madronalib/external/mts-esp/libMTSClient.cpp)
target_include_directories(metamts SYSTEM PUBLIC
    ${META_LIBS}/madronalib/source/app
    ${META_LIBS}/madronalib/external/mts-esp)
target_compile_options(metamts PRIVATE -w)
set_target_properties(metamts PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(META_DSP
    src/dsp/Params.cpp
    src/dsp/Tuning.cpp
    src/dsp/Curve.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Presets.cpp)

set(META_UI
    src/PluginProcessor.cpp
    src/PresetManager.cpp
    src/PluginEditor.cpp
    src/ui/MetaUi.cpp
    src/ui/CurveEditor.cpp
    src/ui/TuningPanel.cpp)

# ---------------------------------------------------------------------------
juce_add_plugin(MetaSynth
    COMPANY_NAME "RNODE"
    BUNDLE_ID com.metaSynth.MetaSynth
    PLUGIN_MANUFACTURER_CODE Mtas
    PLUGIN_CODE Mts1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "MetaSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth)

target_sources(MetaSynth PRIVATE ${META_UI} ${META_DSP})

target_compile_definitions(MetaSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MetaSynth
    PRIVATE
        metadsp
        metamts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: renders the factory programs to WAV (no JUCE needed)
add_executable(meta_render tools/render.cpp ${META_DSP})
target_link_libraries(meta_render PRIVATE metadsp)
target_compile_options(meta_render PRIVATE -O2)

# Analog warmth bench (CPU, bit-exact checksums)
add_executable(meta_warmbench tools/warmbench.cpp ${META_DSP})
target_link_libraries(meta_warmbench PRIVATE metadsp)

# Engine quality bench (aliasing, filter accuracy, CPU per oversampling factor)
add_executable(meta_quality tools/quality.cpp ${META_DSP})
target_link_libraries(meta_quality PRIVATE metadsp)
target_compile_options(meta_quality PRIVATE -O2)

# Curve playback self-test (rates, modes, triggers, tempo sync, editing)
add_executable(meta_curvetest tools/curvetest.cpp ${META_DSP})
target_link_libraries(meta_curvetest PRIVATE metadsp)

# Editor snapshot tool (renders the UI and the curve popup to PNG, no host)
juce_add_console_app(meta_snapshot PRODUCT_NAME "meta_snapshot")
target_sources(meta_snapshot PRIVATE tools/snapshot.cpp ${META_UI} ${META_DSP})
target_compile_definitions(meta_snapshot PRIVATE JucePlugin_Name="MetaSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(meta_snapshot PRIVATE metadsp metamts juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Loads the built VST3 like a host (parameters, programs, audio, state, editor)
juce_add_console_app(meta_hosttest PRODUCT_NAME "meta_hosttest")
target_sources(meta_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(meta_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0)
target_link_libraries(meta_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)

# Preset self test (save / load / replace with curves, factory protection, DAW state)
juce_add_console_app(meta_presettest PRODUCT_NAME "meta_presettest")
target_sources(meta_presettest PRIVATE tools/presettest.cpp ${META_UI} ${META_DSP})
target_compile_definitions(meta_presettest PRIVATE JucePlugin_Name="MetaSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(meta_presettest PRIVATE metadsp metamts juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
