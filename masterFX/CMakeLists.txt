cmake_minimum_required(VERSION 3.22)
project(MasterFX VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Libraries: the same ones as evoPlugin / metaSynth / granuSynth / pearlSynth
# (JUCE, madronalib). A local libs/ folder wins, otherwise evoPlugin's copy is
# used (no second copy on disk). Override with -DMFX_LIBS=...
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(MFX_LIBS "${_default_libs}" CACHE PATH "Folder holding JUCE/ and madronalib/")
get_filename_component(MFX_LIBS "${MFX_LIBS}" ABSOLUTE)
if(NOT EXISTS "${MFX_LIBS}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${MFX_LIBS} (set -DMFX_LIBS=/path/to/libs)")
endif()
message(STATUS "MasterFX libraries: ${MFX_LIBS}")

add_subdirectory("${MFX_LIBS}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# DSP: JUCE independent (the offline test / render tools build without JUCE).
# madronalib is header only here: SVF shelves / bells / high-passes (Cytomic
# forms) of the equaliser and the sidechain filter, and its noise generator.
add_library(mfxdsp INTERFACE)
target_include_directories(mfxdsp INTERFACE src)
target_include_directories(mfxdsp SYSTEM INTERFACE
    "${MFX_LIBS}/madronalib/source/DSP"
    "${MFX_LIBS}/madronalib/source/app")

set(MFX_DSP
    src/dsp/Params.cpp
    src/dsp/Engine.cpp
    src/dsp/Presets.cpp)

set(MFX_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/MasterUi.cpp)

set(MFX_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# ---------------------------------------------------------------------------
juce_add_plugin(MasterFX
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Mfx1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "MasterFX"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Dynamics)

target_sources(MasterFX PRIVATE ${MFX_APP} ${MFX_DSP})
target_compile_definitions(MasterFX PUBLIC ${MFX_DEFS})
target_link_libraries(MasterFX
    PRIVATE
        mfxdsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Measurements of the circuit models (static curves, timing, THD, limiter
# ceiling, latency, null test, CPU). No JUCE.
add_executable(mfx_test tools/mfxtest.cpp ${MFX_DSP})
target_link_libraries(mfx_test PRIVATE mfxdsp)
target_compile_options(mfx_test PRIVATE -O2)

# Offline renderer: a WAV file (or a built-in test mix) through every factory
# program -> WAV. No JUCE.
add_executable(mfx_render tools/render.cpp ${MFX_DSP})
target_link_libraries(mfx_render PRIVATE mfxdsp)
target_compile_options(mfx_render PRIVATE -O2)

# Editor snapshot (PNG) without a host
juce_add_console_app(mfx_snapshot PRODUCT_NAME "mfx_snapshot")
target_sources(mfx_snapshot PRIVATE tools/snapshot.cpp ${MFX_APP} ${MFX_DSP})
target_compile_definitions(mfx_snapshot PRIVATE JucePlugin_Name="MasterFX" ${MFX_DEFS})
target_link_libraries(mfx_snapshot PRIVATE mfxdsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Loads the built VST3 like a host (parameters, programs, audio, latency,
# state, editor)
juce_add_console_app(mfx_hosttest PRODUCT_NAME "mfx_hosttest")
target_sources(mfx_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(mfx_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_MODAL_LOOPS_PERMITTED=1
    ${MFX_DEFS})
target_link_libraries(mfx_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)
