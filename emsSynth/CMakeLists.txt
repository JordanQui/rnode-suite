cmake_minimum_required(VERSION 3.22)
project(Sinthi VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Real-time engine (header-only, JUCE-independent) and its offline tools.
add_library(ems_dsp INTERFACE)
target_include_directories(ems_dsp INTERFACE src)

foreach(tool render env_sim env_law filter_check profile_dump out_check)
  add_executable(ems_${tool} tools/${tool}.cpp)
  target_link_libraries(ems_${tool} PRIVATE ems_dsp)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(ems_${tool} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  endif()
endforeach()

# The plug-in uses the same local JUCE checkout as the other RNODE projects.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
  set(_ems_juce "${CMAKE_CURRENT_SOURCE_DIR}/libs/JUCE")
else()
  set(_ems_juce "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs/JUCE")
endif()
set(EMS_JUCE_DIR "${_ems_juce}" CACHE PATH "JUCE source directory")
if(EXISTS "${EMS_JUCE_DIR}/CMakeLists.txt")
  add_subdirectory("${EMS_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")

  # factory bank, built into the binary (tools/make_presets.py writes it)
  file(GLOB EMS_FACTORY CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/presets/factory/*.emspreset")
  juce_add_binary_data(ems_presets NAMESPACE BinaryData SOURCES ${EMS_FACTORY})

  set(EMS_PLUGIN_SOURCES src/PluginProcessor.cpp src/PluginEditor.cpp src/PresetManager.cpp src/ui/RnodeUi.cpp)
  juce_add_plugin(SinthiPlugin
      COMPANY_NAME "RNODE"
      PLUGIN_MANUFACTURER_CODE Rnod
      PLUGIN_CODE Snth
      FORMATS VST3 AU Standalone
      PRODUCT_NAME "Sinthi"
      IS_SYNTH TRUE
      NEEDS_MIDI_INPUT TRUE
      NEEDS_MIDI_OUTPUT FALSE
      COPY_PLUGIN_AFTER_BUILD FALSE)
  target_sources(SinthiPlugin PRIVATE ${EMS_PLUGIN_SOURCES})
  target_include_directories(SinthiPlugin PRIVATE src)
  target_compile_definitions(SinthiPlugin PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
  target_link_libraries(SinthiPlugin PRIVATE ems_presets juce::juce_audio_utils juce::juce_dsp
      PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

  # processor + editor without a host: render, state, presets, editor snapshot
  juce_add_console_app(ems_smoke PRODUCT_NAME "ems_smoke")
  target_sources(ems_smoke PRIVATE tools/plugin_smoke.cpp ${EMS_PLUGIN_SOURCES})
  target_include_directories(ems_smoke PRIVATE src)
  target_compile_definitions(ems_smoke PRIVATE JucePlugin_Name="Sinthi" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(ems_smoke PRIVATE ems_presets juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()

if(EXISTS "${EMS_JUCE_DIR}/CMakeLists.txt")
  # Loads the built Sinthi.vst3 through JUCE's VST3 host (DAW-like checks)
  juce_add_console_app(ems_vst3_check PRODUCT_NAME "ems_vst3_check")
  target_sources(ems_vst3_check PRIVATE tools/vst3_host_check.cpp)
  target_compile_definitions(ems_vst3_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(ems_vst3_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_recommended_config_flags)
endif()
