cmake_minimum_required(VERSION 3.16)
project(SchlumbergerMix LANGUAGES CXX)
add_library(schlumberger_strip STATIC src/dsp/ChannelStrip.cpp src/dsp/Tme5310.cpp)
target_include_directories(schlumberger_strip PUBLIC src)
target_compile_features(schlumberger_strip PUBLIC cxx_std_17)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  include(CTest)
  if(BUILD_TESTING)
    add_executable(strip_lab tests/lab.cpp)
    target_link_libraries(strip_lab PRIVATE schlumberger_strip)
    add_test(NAME realtime_contract COMMAND strip_lab)
    find_package(Python3 COMPONENTS Interpreter NumPy)
    if(Python3_NumPy_FOUND)
      add_test(NAME measurements COMMAND ${Python3_EXECUTABLE}
               ${CMAKE_CURRENT_SOURCE_DIR}/tests/measure.py $<TARGET_FILE:strip_lab>)
      find_program(NGSPICE ngspice)
      if(NGSPICE)
        add_test(NAME spice_reference COMMAND ${Python3_EXECUTABLE}
          ${CMAKE_CURRENT_SOURCE_DIR}/tests/spice_check.py $<TARGET_FILE:strip_lab> ${NGSPICE})
      endif()
    else()
      message(WARNING "Install NumPy in Python3_EXECUTABLE to enable the spectral tests")
    endif()
  endif()
endif()

option(SCHLUMBERGER_PLUGIN "Build the JUCE channel insert" OFF)
if(SCHLUMBERGER_PLUGIN)
  enable_language(C)
  if(NOT TARGET juce::juce_audio_processors)
    set(SCHLUMBERGER_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs/JUCE" CACHE PATH "JUCE checkout")
    add_subdirectory("${SCHLUMBERGER_JUCE}" JUCE)
  endif()
  set(strip_formats VST3)
  if(APPLE)
    list(APPEND strip_formats AU)
  endif()
  juce_add_plugin(SchlumbergerInsert VERSION 0.1.0
    COMPANY_NAME RNODE BUNDLE_ID audio.rnode.schlumbergerstrip
    PLUGIN_MANUFACTURER_CODE Rnod PLUGIN_CODE Sc51
    FORMATS ${strip_formats} PRODUCT_NAME "schlumbergerMasterFX"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE VST3_CATEGORIES Fx)
  target_sources(SchlumbergerInsert PRIVATE src/PluginProcessor.cpp)
  target_compile_features(SchlumbergerInsert PRIVATE cxx_std_20)
  target_compile_definitions(SchlumbergerInsert PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
  target_link_libraries(SchlumbergerInsert PRIVATE schlumberger_strip juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags)
  if(APPLE)
    foreach(format AU VST3)
      add_custom_command(TARGET SchlumbergerInsert_${format} POST_BUILD
        COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:SchlumbergerInsert_${format}>"
        VERBATIM)
    endforeach()
  endif()
  if(BUILD_TESTING AND CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    juce_add_console_app(strip_hosttest PRODUCT_NAME strip_hosttest VERSION 0.1.0)
    target_sources(strip_hosttest PRIVATE tests/host.cpp)
    target_compile_definitions(strip_hosttest PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0
      JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(strip_hosttest PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
    add_dependencies(strip_hosttest SchlumbergerInsert_VST3)
    add_test(NAME vst3_host COMMAND strip_hosttest "$<TARGET_GENEX_EVAL:SchlumbergerInsert_VST3,$<TARGET_PROPERTY:SchlumbergerInsert_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
  endif()
endif()

if(SCHLUMBERGER_PLUGIN AND CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  add_subdirectory(master)
endif()
