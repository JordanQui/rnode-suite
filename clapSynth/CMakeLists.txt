cmake_minimum_required(VERSION 3.22)
project(ClapSynth VERSION 0.1.0 LANGUAGES C CXX)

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
set(CLP_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE, eurorack and madronalib")
get_filename_component(CLP_LIBS_DIR "${CLP_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${CLP_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${CLP_LIBS_DIR} (set CLP_LIBS_DIR)")
endif()
message(STATUS "ClapSynth libraries: ${CLP_LIBS_DIR}")

add_subdirectory("${CLP_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# Mutable Instruments, the engines the MDM1 plays through MiPlaits / MiBraids:
# the Plaits modal engine (+ stmlib), the Braids tables (sine, oscillator
# increments, waveshaper). Two archives: both resources.cc would
# collide in one.
set(_mi "${CLP_LIBS_DIR}/eurorack")
add_library(mi_plaits STATIC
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
    "${CLP_LIBS_DIR}/madronalib/source/app/MLMTSClient.cpp"
    "${CLP_LIBS_DIR}/madronalib/external/mts-esp/libMTSClient.cpp")
target_include_directories(madronadsp PUBLIC
    "${CLP_LIBS_DIR}/madronalib/source/DSP"
    "${CLP_LIBS_DIR}/madronalib/source/app"
    "${CLP_LIBS_DIR}/madronalib/external/mts-esp"
    "${CLP_LIBS_DIR}/madronalib/external/tuning-library")
target_compile_options(madronadsp PRIVATE -w)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
set(CLP_DSP
    src/dsp/Params.cpp
    src/dsp/Catalog.cpp
    src/dsp/ClapModels.cpp
    src/dsp/MiModels.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(CLP_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/ClapWidgets.cpp)

juce_add_plugin(ClapSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Clp1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "ClapSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(ClapSynth PRIVATE ${CLP_APP} ${CLP_DSP})
target_include_directories(ClapSynth PRIVATE src)
target_compile_definitions(ClapSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(ClapSynth
    PRIVATE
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
add_executable(clp_render tools/render.cpp ${CLP_DSP})
target_include_directories(clp_render PRIVATE src)
target_link_libraries(clp_render PRIVATE mi_braids mi_plaits madronadsp)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(clp_snapshot PRODUCT_NAME "clp_snapshot")
target_sources(clp_snapshot PRIVATE tools/snapshot.cpp ${CLP_APP} ${CLP_DSP})
target_include_directories(clp_snapshot PRIVATE src)
target_compile_definitions(clp_snapshot PRIVATE JucePlugin_Name="ClapSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(clp_snapshot PRIVATE mi_braids mi_plaits madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: presets, program change, state, MIDI playing, engines
juce_add_console_app(clp_selftest PRODUCT_NAME "clp_selftest")
target_sources(clp_selftest PRIVATE tools/selftest.cpp ${CLP_APP} ${CLP_DSP})
target_include_directories(clp_selftest PRIVATE src)
target_compile_definitions(clp_selftest PRIVATE JucePlugin_Name="ClapSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(clp_selftest PRIVATE mi_braids mi_plaits madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Analog warmth bench: CPU per factory sound (average / worst block),
# checksums for bit-exact comparisons, raw renders for A/B measurements,
# checks of the line amplifier
add_executable(clp_warmbench tools/warmbench.cpp ${CLP_DSP})
target_include_directories(clp_warmbench PRIVATE src)
target_link_libraries(clp_warmbench PRIVATE mi_braids mi_plaits madronadsp)
