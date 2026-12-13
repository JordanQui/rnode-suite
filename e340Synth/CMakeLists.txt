cmake_minimum_required(VERSION 3.22)
project(E340Synth VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Libraries: the same ones as evoPlugin (JUCE, madronalib). A local libs/ folder wins, otherwise evoPlugin's copy is used.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/libs")
else()
  set(_default_libs "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs")
endif()
set(E340_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE and madronalib")
get_filename_component(E340_LIBS_DIR "${E340_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${E340_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${E340_LIBS_DIR} (set E340_LIBS_DIR)")
endif()
message(STATUS "E340 libraries: ${E340_LIBS_DIR}")

add_subdirectory("${E340_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# madronalib: DC blocker, MTS-ESP client and the Surge tuning-library (Scala)
add_library(madronadsp STATIC
    "${E340_LIBS_DIR}/madronalib/source/app/MLMTSClient.cpp"
    "${E340_LIBS_DIR}/madronalib/external/mts-esp/libMTSClient.cpp")
target_include_directories(madronadsp PUBLIC
    "${E340_LIBS_DIR}/madronalib/source/DSP"
    "${E340_LIBS_DIR}/madronalib/source/app"
    "${E340_LIBS_DIR}/madronalib/external/mts-esp"
    "${E340_LIBS_DIR}/madronalib/external/tuning-library")
target_compile_options(madronadsp PRIVATE -w)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
set(E340_DSP
    src/dsp/Params.cpp
    src/dsp/Voice.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(E340_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/ui/RnodeUi.cpp
    src/ui/E340Widgets.cpp)

option(E340_INSTALL_PLUGINS "Install AU and VST3 after building" ON)
juce_add_plugin(E340
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE E340
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "E340"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth)

target_sources(E340 PRIVATE ${E340_APP} ${E340_DSP})
target_include_directories(E340 PRIVATE src)
target_compile_definitions(E340 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(E340
    PRIVATE
        madronadsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(APPLE)
  foreach(bundle E340_AU E340_Standalone)
    add_custom_command(TARGET ${bundle} POST_BUILD
        COMMAND codesign --sign - --force "$<TARGET_BUNDLE_DIR:${bundle}>" VERBATIM)
  endforeach()
endif()
if(E340_INSTALL_PLUGINS)
  juce_enable_copy_plugin_step(E340)
endif()

# the voice is one loop: contraction to fused multiply-adds, no errno. No
# -ffast-math: the engine tests for NaN
set_source_files_properties(${E340_DSP} PROPERTIES COMPILE_OPTIONS "-O3;-ffp-contract=fast;-fno-math-errno")

# ---------------------------------------------------------------------------
function(e340_tool name)
  juce_add_console_app(${name} PRODUCT_NAME "${name}")
  target_sources(${name} PRIVATE ${ARGN} ${E340_APP} ${E340_DSP})
  target_include_directories(${name} PRIVATE src)
  target_compile_definitions(${name} PRIVATE JucePlugin_Name="E340" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
  target_link_libraries(${name} PRIVATE madronadsp juce::juce_audio_utils juce::juce_dsp
      juce::juce_recommended_config_flags)
endfunction()
e340_tool(e340_snapshot tools/snapshot.cpp) # the editor to PNG, without a host
e340_tool(e340_selftest tools/selftest.cpp) # plug-in without a host: bank, presets, state, MIDI
target_compile_definitions(e340_selftest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1) # lets the timers run

# no JUCE
add_executable(e340_validate tools/validate.cpp ${E340_DSP}) # DSP tests, CPU
add_executable(e340_render tools/render.cpp ${E340_DSP})     # sounds to WAV, levels, calibration of the bank
foreach(t e340_validate e340_render)
  target_include_directories(${t} PRIVATE src)
  target_link_libraries(${t} PRIVATE madronadsp)
endforeach()

# the installed VST3 through JUCE's hosting layer, like a DAW
juce_add_console_app(e340_vst3_check PRODUCT_NAME "e340_vst3_check")
target_sources(e340_vst3_check PRIVATE tools/vst3_check.cpp)
target_compile_definitions(e340_vst3_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(e340_vst3_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags)

enable_testing()
add_test(NAME cloud_dsp COMMAND e340_validate)
add_test(NAME processor_smoke COMMAND e340_selftest)
add_test(NAME vst3_host COMMAND e340_vst3_check "$<TARGET_BUNDLE_DIR:E340_VST3>")
