cmake_minimum_required(VERSION 3.22)
project(DspLab VERSION 1.0.0 LANGUAGES C CXX)
# Measurement bench shared by the whole suite. It hosts the built VST3s like a
# DAW does, so the same tool measures every plug-in, before and after a change.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs/JUCE" "${CMAKE_BINARY_DIR}/JUCE")
juce_add_console_app(suite_lab PRODUCT_NAME "suite_lab")
target_sources(suite_lab PRIVATE src/suite_lab.cpp)
target_compile_definitions(suite_lab PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(suite_lab PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags)
