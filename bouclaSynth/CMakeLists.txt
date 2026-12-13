cmake_minimum_required(VERSION 3.22)
project(Boucla VERSION 0.2.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Circuit models and offline validation.
# The DSP is header-only C++20, double precision, no allocation in step().
add_library(boucla_dsp INTERFACE)
target_include_directories(boucla_dsp INTERFACE src)

add_executable(boucla_validate tools/validate.cpp)
target_link_libraries(boucla_validate PRIVATE boucla_dsp)

add_executable(boucla_render tools/render.cpp)
target_link_libraries(boucla_render PRIVATE boucla_dsp)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(boucla_validate PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_compile_options(boucla_render PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# The plug-in uses the same local JUCE checkout as the other RNODE projects.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_boucla_juce "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE")
else()
  set(_boucla_juce "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs/JUCE")
endif()
set(BOUCLA_JUCE_DIR "${_boucla_juce}" CACHE PATH "JUCE source directory")
if(EXISTS "${BOUCLA_JUCE_DIR}/CMakeLists.txt")
  add_subdirectory("${BOUCLA_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
  juce_add_plugin(BouclaPlugin
      COMPANY_NAME "RNODE"
      PLUGIN_MANUFACTURER_CODE Rnod
      PLUGIN_CODE Bcl1
      FORMATS VST3 AU Standalone
      PRODUCT_NAME "Boucla"
      IS_SYNTH TRUE
      NEEDS_MIDI_INPUT TRUE
      NEEDS_MIDI_OUTPUT FALSE
      COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(BouclaPlugin PRIVATE src/PluginProcessor.cpp src/PluginEditor.cpp src/ui/RnodeUi.cpp)
  target_include_directories(BouclaPlugin PRIVATE src)
  target_compile_definitions(BouclaPlugin PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(BouclaPlugin PRIVATE juce::juce_audio_utils juce::juce_dsp
      PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

  juce_add_console_app(boucla_smoke PRODUCT_NAME "boucla_smoke")
  target_sources(boucla_smoke PRIVATE tools/plugin_smoke.cpp src/PluginProcessor.cpp src/PluginEditor.cpp src/ui/RnodeUi.cpp)
  target_include_directories(boucla_smoke PRIVATE src)
  target_compile_definitions(boucla_smoke PRIVATE JucePlugin_Name="Boucla" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(boucla_smoke PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

  # Loads the built Boucla.vst3 through JUCE's VST3 host (DAW-like checks)
  juce_add_console_app(boucla_vst3_check PRODUCT_NAME "boucla_vst3_check")
  target_sources(boucla_vst3_check PRIVATE tools/vst3_host_check.cpp)
  target_compile_definitions(boucla_vst3_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(boucla_vst3_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)
endif()
