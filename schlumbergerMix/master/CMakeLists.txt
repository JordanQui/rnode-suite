cmake_minimum_required(VERSION 3.22)
project(SchlumbergerMaster VERSION 0.1.0 LANGUAGES C CXX)

if(NOT TARGET schlumberger_strip)
  add_subdirectory(.. strip)
endif()
set(MASTER_JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../evoPlugin/libs/JUCE" CACHE PATH "JUCE source directory")
if(NOT TARGET juce::juce_audio_processors)
  add_subdirectory("${MASTER_JUCE_DIR}" juce)
endif()
juce_add_plugin(SchlumbergerMaster
  COMPANY_NAME RNODE
  BUNDLE_ID audio.rnode.schlumbergermaster
  PLUGIN_MANUFACTURER_CODE Rnod
  PLUGIN_CODE ScM1
  PRODUCT_NAME "Schlumberger Master"
  FORMATS AU VST3
  VST3_CATEGORIES Fx Tools)
target_sources(SchlumbergerMaster PRIVATE Processor.cpp Editor.cpp)
target_compile_features(SchlumbergerMaster PRIVATE cxx_std_17)
target_compile_definitions(SchlumbergerMaster PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(SchlumbergerMaster PRIVATE schlumberger_strip juce::juce_audio_processors juce::juce_recommended_config_flags)
if(APPLE)
  foreach(format AU VST3)
    add_custom_command(TARGET SchlumbergerMaster_${format} POST_BUILD
      COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:SchlumbergerMaster_${format}>"
      VERBATIM)
  endforeach()
endif()

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  include(CTest)
endif()
if(BUILD_TESTING)
  add_executable(master_measure measure.cpp)
  target_link_libraries(master_measure PRIVATE schlumberger_strip)
  add_test(NAME master_tmp5325 COMMAND master_measure)
endif()
