cmake_minimum_required(VERSION 3.22)
project(Evry1 VERSION 0.1.0 LANGUAGES C CXX)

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
message(STATUS "EVRY-1 libraries: ${KICK_LIBS_DIR}")

add_subdirectory("${KICK_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# Mutable Instruments: the mi-UGens copy of the eurorack code (libs/mi-eurorack,
# sample rates as variables) that the MDM1 plays through MiElements, MiRings,
# MiPlaits and MiBraids: the same sources as the four UGens.
set(MI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/mi-eurorack")
file(GLOB_RECURSE MI_SOURCES CONFIGURE_DEPENDS
    "${MI_DIR}/braids/*.cc" "${MI_DIR}/elements/*.cc" "${MI_DIR}/plaits/*.cc"
    "${MI_DIR}/rings/*.cc" "${MI_DIR}/tides2/*.cc" "${MI_DIR}/omi/*.cc")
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

# libsamplerate (BSD, libsndfile/libsamplerate): the 96 -> 48 kHz converter of
# MiBraids "resamp 1" (SRC_SINC_FASTEST)
set(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libs/libsamplerate")
add_library(samplerate STATIC
    "${SRC_DIR}/samplerate.c" "${SRC_DIR}/src_sinc.c" "${SRC_DIR}/src_linear.c" "${SRC_DIR}/src_zoh.c")
target_include_directories(samplerate PUBLIC "${SRC_DIR}")
target_compile_definitions(samplerate PRIVATE ENABLE_SINC_FAST_CONVERTER=1 HAVE_STDBOOL_H=1 PACKAGE="libsamplerate" VERSION="0.2.2")
target_compile_options(samplerate PRIVATE -w -O2)
set_target_properties(samplerate PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(mutable PUBLIC samplerate)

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
    src/dsp/ScUgens.cpp
    src/dsp/MiUgens.cpp
    src/dsp/Synths.cpp
    src/dsp/SynthsMi.cpp
    src/dsp/SynthsPi.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(KICK_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/EvryWidgets.cpp)

juce_add_plugin(Evry1
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Evr1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "EVRY-1"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth)

target_sources(Evry1 PRIVATE ${KICK_APP} ${KICK_DSP})
target_include_directories(Evry1 PRIVATE src)
target_compile_definitions(Evry1 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Evry1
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
add_executable(evry_render tools/render.cpp ${KICK_DSP})
target_include_directories(evry_render PRIVATE src)
target_link_libraries(evry_render PRIVATE mutable madronadsp)

# Analog warmth bench (CPU, bit-exact checksums)
add_executable(evry_warmbench tools/warmbench.cpp ${KICK_DSP})
target_include_directories(evry_warmbench PRIVATE src)
target_link_libraries(evry_warmbench PRIVATE mutable madronadsp)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(evry_snapshot PRODUCT_NAME "evry_snapshot")
target_sources(evry_snapshot PRIVATE tools/snapshot.cpp ${KICK_APP} ${KICK_DSP})
target_include_directories(evry_snapshot PRIVATE src)
target_compile_definitions(evry_snapshot PRIVATE JucePlugin_Name="EVRY-1" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(evry_snapshot PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: engines, presets, program change, state, MIDI playing
juce_add_console_app(evry_selftest PRODUCT_NAME "evry_selftest")
target_sources(evry_selftest PRIVATE tools/selftest.cpp ${KICK_APP} ${KICK_DSP})
target_include_directories(evry_selftest PRIVATE src)
target_compile_definitions(evry_selftest PRIVATE JucePlugin_Name="EVRY-1" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(evry_selftest PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
