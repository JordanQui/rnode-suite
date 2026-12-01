cmake_minimum_required(VERSION 3.22)
project(D1000Synth VERSION 0.1.0 LANGUAGES C CXX)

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
set(D1K_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE, eurorack and madronalib")
get_filename_component(D1K_LIBS_DIR "${D1K_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${D1K_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${D1K_LIBS_DIR} (set D1K_LIBS_DIR)")
endif()
message(STATUS "D1000Synth libraries: ${D1K_LIBS_DIR}")

add_subdirectory("${D1K_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# ---------------------------------------------------------------------------
set(D1K_DSP
    src/dsp/Params.cpp
    src/dsp/Voices.cpp
    src/dsp/Engine.cpp)
set(D1K_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/D1kWidgets.cpp)

juce_add_plugin(D1000Synth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE D1k1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "D1000Synth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(D1000Synth PRIVATE ${D1K_APP} ${D1K_DSP})
target_include_directories(D1000Synth PRIVATE src)
target_compile_definitions(D1000Synth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(D1000Synth
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: plays the factory kits to WAV (no JUCE)
add_executable(d1k_render tools/render.cpp ${D1K_DSP})
target_include_directories(d1k_render PRIVATE src)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(d1k_snapshot PRODUCT_NAME "d1k_snapshot")
target_sources(d1k_snapshot PRIVATE tools/snapshot.cpp ${D1K_APP} ${D1K_DSP})
target_include_directories(d1k_snapshot PRIVATE src)
target_compile_definitions(d1k_snapshot PRIVATE JucePlugin_Name="D1000Synth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(d1k_snapshot PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: presets, program change, state, MIDI playing
juce_add_console_app(d1k_selftest PRODUCT_NAME "d1k_selftest")
target_sources(d1k_selftest PRIVATE tools/selftest.cpp ${D1K_APP} ${D1K_DSP})
target_include_directories(d1k_selftest PRIVATE src)
target_compile_definitions(d1k_selftest PRIVATE JucePlugin_Name="D1000Synth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(d1k_selftest PRIVATE juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
