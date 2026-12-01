cmake_minimum_required(VERSION 3.22)
project(PearlSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Libraries: the same ones as evoPlugin (JUCE, Mutable Instruments eurorack,
# madronalib). A local libs/ folder wins, otherwise evoPlugin's copy is used.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(PEARL_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE, eurorack and madronalib")
get_filename_component(PEARL_LIBS_DIR "${PEARL_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${PEARL_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${PEARL_LIBS_DIR} (set PEARL_LIBS_DIR)")
endif()
message(STATUS "PearlSynth libraries: ${PEARL_LIBS_DIR}")

add_subdirectory("${PEARL_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# Mutable Instruments: stmlib (polyBLAMP, one-pole CV filters, random) and the
# Plaits smooth random generator used for the thermal drift.
add_library(mutable STATIC
    "${PEARL_LIBS_DIR}/eurorack/stmlib/utils/random.cc"
    "${PEARL_LIBS_DIR}/eurorack/stmlib/dsp/units.cc")
target_include_directories(mutable PUBLIC "${PEARL_LIBS_DIR}/eurorack")
target_compile_definitions(mutable PUBLIC TEST=1)
target_compile_options(mutable PRIVATE -w -O2)
set_target_properties(mutable PROPERTIES POSITION_INDEPENDENT_CODE ON)

# madronalib: noise generator, SVF filters, DC blocker, MTS-ESP client and the
# Surge tuning-library (Scala)
add_library(madronadsp STATIC
    "${PEARL_LIBS_DIR}/madronalib/source/app/MLMTSClient.cpp"
    "${PEARL_LIBS_DIR}/madronalib/external/mts-esp/libMTSClient.cpp")
target_include_directories(madronadsp PUBLIC
    "${PEARL_LIBS_DIR}/madronalib/source/DSP"
    "${PEARL_LIBS_DIR}/madronalib/source/app"
    "${PEARL_LIBS_DIR}/madronalib/external/mts-esp"
    "${PEARL_LIBS_DIR}/madronalib/external/tuning-library")
target_compile_options(madronadsp PRIVATE -w)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
set(PEARL_DSP
    src/dsp/Params.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(PEARL_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/PearlWidgets.cpp)

juce_add_plugin(PearlSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Prl1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "PearlSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(PearlSynth PRIVATE ${PEARL_APP} ${PEARL_DSP})
target_include_directories(PearlSynth PRIVATE src)
target_compile_definitions(PearlSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(PearlSynth
    PRIVATE
        mutable
        madronadsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: plays the factory sounds to WAV (no JUCE)
add_executable(prl_render tools/render.cpp ${PEARL_DSP})
target_include_directories(prl_render PRIVATE src)
target_link_libraries(prl_render PRIVATE mutable madronadsp)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(prl_snapshot PRODUCT_NAME "prl_snapshot")
target_sources(prl_snapshot PRIVATE tools/snapshot.cpp ${PEARL_APP} ${PEARL_DSP})
target_include_directories(prl_snapshot PRIVATE src)
target_compile_definitions(prl_snapshot PRIVATE JucePlugin_Name="PearlSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(prl_snapshot PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: presets, program change, state, MIDI playing
juce_add_console_app(prl_selftest PRODUCT_NAME "prl_selftest")
target_sources(prl_selftest PRIVATE tools/selftest.cpp ${PEARL_APP} ${PEARL_DSP})
target_include_directories(prl_selftest PRIVATE src)
target_compile_definitions(prl_selftest PRIVATE JucePlugin_Name="PearlSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(prl_selftest PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
