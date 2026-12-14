cmake_minimum_required(VERSION 3.22)
project(ClapSynth VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# JUCE: a local libs/ folder wins, otherwise evoPlugin's copy is used.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(CLP_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE")
get_filename_component(CLP_LIBS_DIR "${CLP_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${CLP_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${CLP_LIBS_DIR} (set CLP_LIBS_DIR)")
endif()
message(STATUS "ClapSynth libraries: ${CLP_LIBS_DIR}")

add_subdirectory("${CLP_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# ---------------------------------------------------------------------------
set(CLP_DSP
    src/dsp/Params.cpp
    src/dsp/Additive.cpp
    src/dsp/Engine.cpp)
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
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: plays hits to a raw file (no JUCE), for tools/compare.py
add_executable(clp_render tools/render.cpp ${CLP_DSP})
target_include_directories(clp_render PRIVATE src)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(clp_snapshot PRODUCT_NAME "clp_snapshot")
target_sources(clp_snapshot PRIVATE tools/snapshot.cpp ${CLP_APP} ${CLP_DSP})
target_include_directories(clp_snapshot PRIVATE src)
target_compile_definitions(clp_snapshot PRIVATE JucePlugin_Name="ClapSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(clp_snapshot PRIVATE juce::juce_audio_utils
    juce::juce_recommended_config_flags)

# Processor self test: presets, program change, state, MIDI playing, reference
juce_add_console_app(clp_selftest PRODUCT_NAME "clp_selftest")
target_sources(clp_selftest PRIVATE tools/selftest.cpp ${CLP_APP} ${CLP_DSP})
target_include_directories(clp_selftest PRIVATE src)
target_compile_definitions(clp_selftest PRIVATE JucePlugin_Name="ClapSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(clp_selftest PRIVATE juce::juce_audio_utils
    juce::juce_recommended_config_flags)
