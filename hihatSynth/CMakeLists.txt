cmake_minimum_required(VERSION 3.22)
project(HihatSynth VERSION 0.1.0 LANGUAGES C CXX)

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
set(HHT_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE, eurorack and madronalib")
get_filename_component(HHT_LIBS_DIR "${HHT_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${HHT_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${HHT_LIBS_DIR} (set HHT_LIBS_DIR)")
endif()
message(STATUS "HihatSynth libraries: ${HHT_LIBS_DIR}")

add_subdirectory("${HHT_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# Mutable Instruments, the engines the MDM1 plays through MiPlaits / MiBraids:
# the Plaits hi-hat and modal engines (+ stmlib), the Braids tables (SVF,
# oscillator increments, waveshaper). Two archives: both resources.cc would
# collide in one.
set(_mi "${HHT_LIBS_DIR}/eurorack")
add_library(mi_plaits STATIC
    "${_mi}/plaits/dsp/engine/hi_hat_engine.cc"
    "${_mi}/plaits/dsp/engine/modal_engine.cc"
    "${_mi}/plaits/dsp/physical_modelling/modal_voice.cc"
    "${_mi}/plaits/dsp/physical_modelling/resonator.cc"
    "${_mi}/plaits/resources.cc"
    "${_mi}/stmlib/utils/random.cc"
    "${_mi}/stmlib/dsp/units.cc")
target_include_directories(mi_plaits PUBLIC "${_mi}")
target_compile_definitions(mi_plaits PUBLIC TEST=1)
target_compile_options(mi_plaits PRIVATE -w -O2)
set_target_properties(mi_plaits PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(mi_braids STATIC "${_mi}/braids/resources.cc")
target_include_directories(mi_braids PUBLIC "${_mi}")
target_compile_definitions(mi_braids PUBLIC TEST=1)
target_compile_options(mi_braids PRIVATE -w -O2)
set_target_properties(mi_braids PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(mi_braids PUBLIC mi_plaits)

# madronalib: DC blocker, MTS-ESP client and the Surge tuning-library (Scala)
add_library(madronadsp STATIC
    "${HHT_LIBS_DIR}/madronalib/source/app/MLMTSClient.cpp"
    "${HHT_LIBS_DIR}/madronalib/external/mts-esp/libMTSClient.cpp")
target_include_directories(madronadsp PUBLIC
    "${HHT_LIBS_DIR}/madronalib/source/DSP"
    "${HHT_LIBS_DIR}/madronalib/source/app"
    "${HHT_LIBS_DIR}/madronalib/external/mts-esp"
    "${HHT_LIBS_DIR}/madronalib/external/tuning-library")
target_compile_options(madronadsp PRIVATE -w)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
juce_add_binary_data(ride_bank NAMESPACE RideBank SOURCES assets/IstanbulRide.bin)

set(HHT_DSP
    src/dsp/AdditiveRide.cpp
    src/dsp/AdditiveHats.cpp
    src/dsp/Params.cpp
    src/dsp/Catalog.cpp
    src/dsp/HatModels.cpp
    src/dsp/MiModels.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(HHT_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/HatWidgets.cpp)

option(HHT_INSTALL_AFTER_BUILD "Install plugin bundles after linking" ON)
juce_add_plugin(HihatSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Hht1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "HihatSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${HHT_INSTALL_AFTER_BUILD}
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(HihatSynth PRIVATE ${HHT_APP} ${HHT_DSP})
target_include_directories(HihatSynth PRIVATE src)
target_compile_definitions(HihatSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(HihatSynth
    PRIVATE
        ride_bank
        mi_braids
        mi_plaits
        madronadsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: plays an engine / a factory sound to WAV (no JUCE)
add_executable(hht_render tools/render.cpp ${HHT_DSP})
target_include_directories(hht_render PRIVATE src)
target_link_libraries(hht_render PRIVATE ride_bank mi_braids mi_plaits madronadsp juce::juce_dsp)
target_compile_definitions(hht_render PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(hht_snapshot PRODUCT_NAME "hht_snapshot")
target_sources(hht_snapshot PRIVATE tools/snapshot.cpp ${HHT_APP} ${HHT_DSP})
target_include_directories(hht_snapshot PRIVATE src)
target_compile_definitions(hht_snapshot PRIVATE JucePlugin_Name="HihatSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(hht_snapshot PRIVATE ride_bank mi_braids mi_plaits madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: presets, program change, state, MIDI playing, engines
juce_add_console_app(hht_selftest PRODUCT_NAME "hht_selftest")
target_sources(hht_selftest PRIVATE tools/selftest.cpp ${HHT_APP} ${HHT_DSP})
target_include_directories(hht_selftest PRIVATE src)
target_compile_definitions(hht_selftest PRIVATE JucePlugin_Name="HihatSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(hht_selftest PRIVATE ride_bank mi_braids mi_plaits madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Analog warmth bench: CPU per factory sound (average / worst block),
# checksums for bit-exact comparisons, raw renders for A/B measurements,
# checks of the line amplifier
add_executable(hht_warmbench tools/warmbench.cpp ${HHT_DSP})
target_include_directories(hht_warmbench PRIVATE src)
target_link_libraries(hht_warmbench PRIVATE ride_bank mi_braids mi_plaits madronadsp juce::juce_dsp)
target_compile_definitions(hht_warmbench PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
