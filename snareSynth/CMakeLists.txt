cmake_minimum_required(VERSION 3.22)
project(SnareSynth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Libraries: the same ones as evoPlugin / pearlSynth. A local libs/ folder
# wins, otherwise evoPlugin's copy is used. Only JUCE is compiled; stmlib
# (Mutable Instruments) is used header only (polyBLAMP of the 909 VCOs).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(SNARE_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE and eurorack")
get_filename_component(SNARE_LIBS_DIR "${SNARE_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${SNARE_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${SNARE_LIBS_DIR} (set SNARE_LIBS_DIR)")
endif()
message(STATUS "SnareSynth libraries: ${SNARE_LIBS_DIR}")

add_subdirectory("${SNARE_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

add_library(mutable INTERFACE)
target_include_directories(mutable INTERFACE "${SNARE_LIBS_DIR}/eurorack")
target_compile_definitions(mutable INTERFACE TEST=1)

# ---------------------------------------------------------------------------
set(SNARE_DSP
    src/dsp/Params.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp)
set(SNARE_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/SnareWidgets.cpp)

juce_add_plugin(SnareSynth
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Snr1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "SnareSynth"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth Drum)

target_sources(SnareSynth PRIVATE ${SNARE_APP} ${SNARE_DSP})
target_include_directories(SnareSynth PRIVATE src)
target_compile_definitions(SnareSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(SnareSynth
    PRIVATE
        mutable
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: plays the factory sounds to WAV (no JUCE)
add_executable(snr_render tools/render.cpp ${SNARE_DSP})
target_include_directories(snr_render PRIVATE src)
target_link_libraries(snr_render PRIVATE mutable)
target_compile_options(snr_render PRIVATE -O2)

# Same renderer with the 32-bit engine (SNR_FLOAT32, Real.h): comparison renders
add_executable(snr_render_f32 tools/render.cpp ${SNARE_DSP})
target_include_directories(snr_render_f32 PRIVATE src)
target_compile_definitions(snr_render_f32 PRIVATE SNR_FLOAT32=1)
target_link_libraries(snr_render_f32 PRIVATE mutable)
target_compile_options(snr_render_f32 PRIVATE -O2)

# Editor snapshot (renders the UI to PNG without a host)
juce_add_console_app(snr_snapshot PRODUCT_NAME "snr_snapshot")
target_sources(snr_snapshot PRIVATE tools/snapshot.cpp ${SNARE_APP} ${SNARE_DSP})
target_include_directories(snr_snapshot PRIVATE src)
target_compile_definitions(snr_snapshot PRIVATE JucePlugin_Name="SnareSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(snr_snapshot PRIVATE mutable juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: presets, program change, state, MIDI playing, models
juce_add_console_app(snr_selftest PRODUCT_NAME "snr_selftest")
target_sources(snr_selftest PRIVATE tools/selftest.cpp ${SNARE_APP} ${SNARE_DSP})
target_include_directories(snr_selftest PRIVATE src)
target_compile_definitions(snr_selftest PRIVATE JucePlugin_Name="SnareSynth" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(snr_selftest PRIVATE mutable juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Loads the built VST3 like a host does
juce_add_console_app(snr_hosttest PRODUCT_NAME "snr_hosttest")
target_sources(snr_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(snr_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0)
target_link_libraries(snr_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)

# Analog warmth bench: CPU per factory sound (average / worst block),
# checksums for bit-exact comparisons, raw renders for A/B measurements
add_executable(snr_warmbench tools/warmbench.cpp ${SNARE_DSP})
target_include_directories(snr_warmbench PRIVATE src)
target_link_libraries(snr_warmbench PRIVATE mutable)
