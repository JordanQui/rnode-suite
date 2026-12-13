cmake_minimum_required(VERSION 3.22)
project(CloudFX VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Libraries: the same ones as evoPlugin (JUCE, Mutable Instruments eurorack).
# A local libs/ folder wins, otherwise evoPlugin's copy is used (no second
# copy on disk). Override with -DCLD_LIBS=...
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(CLD_LIBS "${_default_libs}" CACHE PATH "Folder holding JUCE/ and eurorack/")
get_filename_component(CLD_LIBS "${CLD_LIBS}" ABSOLUTE)
if(NOT EXISTS "${CLD_LIBS}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${CLD_LIBS} (set -DCLD_LIBS=/path/to/libs)")
endif()
if(NOT EXISTS "${CLD_LIBS}/eurorack/clouds/dsp/granular_processor.cc")
  message(FATAL_ERROR "Mutable Instruments eurorack (clouds) not found in ${CLD_LIBS}")
endif()
message(STATUS "CloudFX libraries: ${CLD_LIBS}")

# Mutable Instruments Clouds (MIT): the granular processor of the module,
# with the parts of stmlib it uses. TEST=1 selects the portable code paths of
# stmlib (no ARM intrinsics, ShyFFT instead of CMSIS). Two files come from
# src/mi_patches (fixes, see the README there), found before the submodule.
set(MI "${CLD_LIBS}/eurorack")
set(MI_PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/src/mi_patches")
add_library(clouds STATIC
    "${MI_PATCHES}/clouds/dsp/correlator.cc"
    "${MI}/clouds/dsp/granular_processor.cc"
    "${MI}/clouds/dsp/mu_law.cc"
    "${MI}/clouds/dsp/pvoc/frame_transformation.cc"
    "${MI}/clouds/dsp/pvoc/phase_vocoder.cc"
    "${MI}/clouds/dsp/pvoc/stft.cc"
    "${MI}/clouds/resources.cc"
    "${MI}/stmlib/dsp/atan.cc"
    "${MI}/stmlib/dsp/units.cc"
    "${MI}/stmlib/utils/random.cc")
target_include_directories(clouds SYSTEM BEFORE PUBLIC "${MI_PATCHES}" "${MI}")
target_compile_definitions(clouds PUBLIC TEST=1)
target_compile_options(clouds PRIVATE -w -O2)
set_target_properties(clouds PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_subdirectory("${CLD_LIBS}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# ---------------------------------------------------------------------------
set(CLD_DSP
    src/dsp/Params.cpp
    src/dsp/Engine.cpp)
set(CLD_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/CloudWidgets.cpp)
set(CLD_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# An audio effect that also takes MIDI: a note on is the TRIGGER input of the
# module, the held note its gate (AU: music effect, aumf)
juce_add_plugin(CloudFX
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Cld1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "CloudFX"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    VST3_CATEGORIES Fx Delay Reverb)

target_sources(CloudFX PRIVATE ${CLD_APP} ${CLD_DSP})
target_include_directories(CloudFX PRIVATE src)
target_compile_definitions(CloudFX PUBLIC ${CLD_DEFS})
target_link_libraries(CloudFX
    PRIVATE
        clouds
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Engine tests (latency, converters, every mode x quality, freeze, trigger,
# NaN, CPU). No JUCE.
add_executable(cld_test tools/cldtest.cpp ${CLD_DSP})
target_include_directories(cld_test PRIVATE src)
target_link_libraries(cld_test PRIVATE clouds)
target_compile_options(cld_test PRIVATE -O2)

# Offline renderer: a WAV file (or a built-in test signal) through every
# factory program -> WAV. No JUCE.
add_executable(cld_render tools/render.cpp ${CLD_DSP})
target_include_directories(cld_render PRIVATE src)
target_link_libraries(cld_render PRIVATE clouds)
target_compile_options(cld_render PRIVATE -O2)

# Editor snapshot (PNG) without a host
juce_add_console_app(cld_snapshot PRODUCT_NAME "cld_snapshot")
target_sources(cld_snapshot PRIVATE tools/snapshot.cpp ${CLD_APP} ${CLD_DSP})
target_include_directories(cld_snapshot PRIVATE src)
target_compile_definitions(cld_snapshot PRIVATE JucePlugin_Name="CloudFX" ${CLD_DEFS})
target_link_libraries(cld_snapshot PRIVATE clouds juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Processor self test: parameters, programs, state, MIDI trigger, bypass
juce_add_console_app(cld_selftest PRODUCT_NAME "cld_selftest")
target_sources(cld_selftest PRIVATE tools/selftest.cpp ${CLD_APP} ${CLD_DSP})
target_include_directories(cld_selftest PRIVATE src)
target_compile_definitions(cld_selftest PRIVATE JucePlugin_Name="CloudFX" ${CLD_DEFS})
target_link_libraries(cld_selftest PRIVATE clouds juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Loads the built VST3 like a host (parameters, programs, latency, audio,
# state, editor)
juce_add_console_app(cld_hosttest PRODUCT_NAME "cld_hosttest")
target_sources(cld_hosttest PRIVATE tools/hosttest.cpp)
target_compile_definitions(cld_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_MODAL_LOOPS_PERMITTED=1
    ${CLD_DEFS})
target_link_libraries(cld_hosttest PRIVATE juce::juce_audio_processors juce::juce_audio_utils
    juce::juce_recommended_config_flags)
