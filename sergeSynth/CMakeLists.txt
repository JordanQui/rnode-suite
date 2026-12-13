cmake_minimum_required(VERSION 3.22)
project(Serge VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Real-time engine (header-only, JUCE-independent) and its offline tools.
add_library(serge_dsp INTERFACE)
target_include_directories(serge_dsp INTERFACE src)

foreach(tool render validate)
  add_executable(serge_${tool} tools/${tool}.cpp)
  target_link_libraries(serge_${tool} PRIVATE serge_dsp)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(serge_${tool} PRIVATE -O3 -Wall -Wextra)
  endif()
endforeach()

# The plug-in uses the same local JUCE checkout as the other RNODE projects.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_serge_juce "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE")
else()
  set(_serge_juce "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs/JUCE")
endif()
set(SERGE_JUCE_DIR "${_serge_juce}" CACHE PATH "JUCE source directory")
if(EXISTS "${SERGE_JUCE_DIR}/CMakeLists.txt")
  add_subdirectory("${SERGE_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")

  # factory bank, built into the binary (tools/make_presets.py writes it)
  file(GLOB SERGE_FACTORY CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/presets/factory/*.sergepreset")
  juce_add_binary_data(serge_presets NAMESPACE BinaryData SOURCES ${SERGE_FACTORY})

  set(SERGE_PLUGIN_SOURCES src/PluginProcessor.cpp src/PluginEditor.cpp src/PresetManager.cpp src/ui/RnodeUi.cpp src/ui/RackView.cpp)
  juce_add_plugin(SergePlugin
      COMPANY_NAME "RNODE"
      PLUGIN_MANUFACTURER_CODE Rnod
      PLUGIN_CODE Srg1
      FORMATS VST3 AU Standalone
      PRODUCT_NAME "Serge"
      IS_SYNTH TRUE
      NEEDS_MIDI_INPUT TRUE
      NEEDS_MIDI_OUTPUT FALSE
      COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(SergePlugin PRIVATE ${SERGE_PLUGIN_SOURCES})
  target_include_directories(SergePlugin PRIVATE src)
  target_compile_definitions(SergePlugin PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(SergePlugin PRIVATE serge_presets juce::juce_audio_utils juce::juce_dsp
      PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

  # processor + editor without a host: render, state, cables, presets, editor snapshot
  juce_add_console_app(serge_smoke PRODUCT_NAME "serge_smoke")
  target_sources(serge_smoke PRIVATE tools/plugin_smoke.cpp ${SERGE_PLUGIN_SOURCES})
  target_include_directories(serge_smoke PRIVATE src)
  target_compile_definitions(serge_smoke PRIVATE JucePlugin_Name="Serge" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(serge_smoke PRIVATE serge_presets juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

  # loads the built Serge.vst3 through JUCE's VST3 host (DAW-like checks)
  juce_add_console_app(serge_vst3_check PRODUCT_NAME "serge_vst3_check")
  target_sources(serge_vst3_check PRIVATE tools/vst3_host_check.cpp)
  target_compile_definitions(serge_vst3_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(serge_vst3_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)
endif()
