cmake_minimum_required(VERSION 3.22)
project(TomSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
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
set(KICK_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE, eurorack and madronalib")
get_filename_component(KICK_LIBS_DIR "${KICK_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${KICK_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${KICK_LIBS_DIR} (set KICK_LIBS_DIR)")
endif()
message(STATUS "TomSynth libraries: ${KICK_LIBS_DIR}")

add_subdirectory("${KICK_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# Mutable Instruments: the mi-UGens copy of the eurorack code (libs/mi-eurorack,
# sample rates as variables) that the MDM1 plays through MiElements, MiRings,
# MiPlaits and MiBraids: the same sources as the four UGens.
set(MI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/mi-eurorack")
file(GLOB_RECURSE MI_SOURCES CONFIGURE_DEPENDS
    "${MI_DIR}/braids/*.cc" "${MI_DIR}/elements/*.cc" "${MI_DIR}/plaits/*.cc"
    "${MI_DIR}/rings/*.cc")
list(FILTER MI_SOURCES EXCLUDE REGEX "/settings\\.cc$")
list(APPEND MI_SOURCES
    "${MI_DIR}/stmlib/utils/random.cc"
    "${MI_DIR}/stmlib/dsp/atan.cc"
    "${MI_DIR}/stmlib/dsp/units.cc")
add_library(mutable STATIC ${MI_SOURCES})
target_include_directories(mutable PUBLIC "${MI_DIR}")
target_compile_definitions(mutable PUBLIC TEST=1)
target_compile_options(mutable PRIVATE -w -O2)
set_target_properties(mutable PROPERTIES POSITION_INDEPENDENT_CODE ON)

# madronalib: DC blocker, MTS-ESP client and the Surge tuning-library (Scala)
add_library(madronadsp STATIC
    "${KICK_LIBS_DIR}/madronalib/source/app/MLMTSClient.cpp"
    "${KICK_LIBS_DIR}/madronalib/external/mts-esp/libMTSClient.cpp")
target_include_directories(madronadsp PUBLIC
    "${KICK_LIBS_DIR}/madronalib/source/DSP"
    "${KICK_LIBS_DIR}/madronalib/source/app"
    "${KICK_LIBS_DIR}/madronalib/external/mts-esp"
    "${KICK_LIBS_DIR}/madronalib/external/tuning-library")
target_compile_options(madronadsp PRIVATE -w)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
set(KICK_DSP
    src/dsp/Params.cpp
    src/dsp/Toms.cpp
    src/dsp/MiToms.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(KICK_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/TomWidgets.cpp)

juce_add_plugin(TomSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Tom1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "TomSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(TomSynth PRIVATE ${KICK_APP} ${KICK_DSP})
target_include_directories(TomSynth PRIVATE src)
target_compile_definitions(TomSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(TomSynth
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
add_executable(tom_render tools/render.cpp ${KICK_DSP})
target_include_directories(tom_render PRIVATE src)
target_link_libraries(tom_render PRIVATE mutable madronadsp)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(tom_snapshot PRODUCT_NAME "tom_snapshot")
target_sources(tom_snapshot PRIVATE tools/snapshot.cpp ${KICK_APP} ${KICK_DSP})
target_include_directories(tom_snapshot PRIVATE src)
target_compile_definitions(tom_snapshot PRIVATE JucePlugin_Name="TomSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(tom_snapshot PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: engines, presets, program change, state, MIDI playing
juce_add_console_app(tom_selftest PRODUCT_NAME "tom_selftest")
target_sources(tom_selftest PRIVATE tools/selftest.cpp ${KICK_APP} ${KICK_DSP})
target_include_directories(tom_selftest PRIVATE src)
target_compile_definitions(tom_selftest PRIVATE JucePlugin_Name="TomSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(tom_selftest PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Analog warmth bench: CPU per factory sound (average / worst block),
# checksums for bit-exact comparisons, raw renders for A/B measurements
add_executable(tom_warmbench tools/warmbench.cpp ${KICK_DSP})
target_include_directories(tom_warmbench PRIVATE src)
target_link_libraries(tom_warmbench PRIVATE mutable madronadsp)
