cmake_minimum_required(VERSION 3.22)
project(KickSynth VERSION 0.1.0 LANGUAGES C CXX)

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
message(STATUS "KickSynth libraries: ${KICK_LIBS_DIR}")

add_subdirectory("${KICK_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# Mutable Instruments: stmlib (SVF, soft clip, units), the Plaits analog bass
# drum (headers) and the Braids lookup tables (SVF cutoff / damping, sine of
# the signature waveshaper) used by the Braids KICK.
add_library(mutable STATIC
    "${KICK_LIBS_DIR}/eurorack/stmlib/utils/random.cc"
    "${KICK_LIBS_DIR}/eurorack/stmlib/dsp/units.cc"
    "${KICK_LIBS_DIR}/eurorack/braids/resources.cc")
target_include_directories(mutable PUBLIC "${KICK_LIBS_DIR}/eurorack")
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
    src/dsp/Kicks.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(KICK_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/KickWidgets.cpp)

juce_add_plugin(KickSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Kck1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "KickSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(KickSynth PRIVATE ${KICK_APP} ${KICK_DSP})
target_include_directories(KickSynth PRIVATE src)
target_compile_definitions(KickSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(KickSynth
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
add_executable(kck_render tools/render.cpp ${KICK_DSP})
target_include_directories(kck_render PRIVATE src)
target_link_libraries(kck_render PRIVATE mutable madronadsp)

# The same renderer with the 32-bit engine (KCK_FLOAT32), to measure what the
# 64-bit engine changes
add_executable(kck_render32 tools/render.cpp ${KICK_DSP})
target_include_directories(kck_render32 PRIVATE src)
target_compile_definitions(kck_render32 PRIVATE KCK_FLOAT32=1)
target_link_libraries(kck_render32 PRIVATE mutable madronadsp)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(kck_snapshot PRODUCT_NAME "kck_snapshot")
target_sources(kck_snapshot PRIVATE tools/snapshot.cpp ${KICK_APP} ${KICK_DSP})
target_include_directories(kck_snapshot PRIVATE src)
target_compile_definitions(kck_snapshot PRIVATE JucePlugin_Name="KickSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(kck_snapshot PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: engines, presets, program change, state, MIDI playing
juce_add_console_app(kck_selftest PRODUCT_NAME "kck_selftest")
target_sources(kck_selftest PRIVATE tools/selftest.cpp ${KICK_APP} ${KICK_DSP})
target_include_directories(kck_selftest PRIVATE src)
target_compile_definitions(kck_selftest PRIVATE JucePlugin_Name="KickSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(kck_selftest PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Analog warmth bench: CPU (average / worst block) and measurements of the
# warm circuit (harmonics, intermodulation, recovery, aliasing)
add_executable(kck_warmbench tools/warmbench.cpp ${KICK_DSP})
target_include_directories(kck_warmbench PRIVATE src)
target_link_libraries(kck_warmbench PRIVATE mutable madronadsp)
