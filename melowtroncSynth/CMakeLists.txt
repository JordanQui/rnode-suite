cmake_minimum_required(VERSION 3.22)
project(Melowtronc VERSION 0.1.0 LANGUAGES C CXX)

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
set(MLT_LIBS_DIR "${_default_libs}" CACHE PATH "Folder holding JUCE and madronalib")
get_filename_component(MLT_LIBS_DIR "${MLT_LIBS_DIR}" ABSOLUTE)
if(NOT EXISTS "${MLT_LIBS_DIR}/JUCE/CMakeLists.txt")
  message(FATAL_ERROR "JUCE not found in ${MLT_LIBS_DIR} (set MLT_LIBS_DIR)")
endif()
message(STATUS "Melowtronc libraries: ${MLT_LIBS_DIR}")

add_subdirectory("${MLT_LIBS_DIR}/JUCE" "${CMAKE_BINARY_DIR}/JUCE")

# madronalib: DC blocker, MTS-ESP client and the Surge tuning-library (Scala)
add_library(madronadsp STATIC
    "${MLT_LIBS_DIR}/madronalib/source/app/MLMTSClient.cpp"
    "${MLT_LIBS_DIR}/madronalib/external/mts-esp/libMTSClient.cpp")
target_include_directories(madronadsp PUBLIC
    "${MLT_LIBS_DIR}/madronalib/source/DSP"
    "${MLT_LIBS_DIR}/madronalib/source/app"
    "${MLT_LIBS_DIR}/madronalib/external/mts-esp"
    "${MLT_LIBS_DIR}/madronalib/external/tuning-library")
target_compile_options(madronadsp PRIVATE -w)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
set(MLT_DSP
    src/dsp/Params.cpp
    src/dsp/Engine.cpp
    src/dsp/Tuning.cpp)
set(MLT_APP
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/PresetManager.cpp
    src/TapeLibrary.cpp
    src/ui/RnodeUi.cpp
    src/ui/MelowWidgets.cpp)

juce_add_plugin(Melowtronc
    COMPANY_NAME "RNODE"
    PLUGIN_MANUFACTURER_CODE Rnod
    PLUGIN_CODE Mlw1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Melowtronc"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Sampler)

target_sources(Melowtronc PRIVATE ${MLT_APP} ${MLT_DSP})
target_include_directories(Melowtronc PRIVATE src)
target_compile_definitions(Melowtronc PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Melowtronc
    PRIVATE
        madronadsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The tapes travel in the bundles: Contents/Resources/Tapes
file(GLOB MLT_TAPES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tapes/*.ogg")
foreach(fmt VST3 AU Standalone)
  if(TARGET Melowtronc_${fmt})
    target_sources(Melowtronc_${fmt} PRIVATE ${MLT_TAPES})
    # a new tape must reach the installed copy: signing and copying follow the link
    set_property(TARGET Melowtronc_${fmt} APPEND PROPERTY LINK_DEPENDS ${MLT_TAPES})
  endif()
endforeach()
set_source_files_properties(${MLT_TAPES} PROPERTIES HEADER_FILE_ONLY ON MACOSX_PACKAGE_LOCATION "Resources/Tapes")

if(APPLE AND TARGET Melowtronc_Standalone) # JUCE signs the plug-ins, not the application
  add_custom_command(TARGET Melowtronc_Standalone POST_BUILD
      COMMAND codesign --sign - --force "$<TARGET_BUNDLE_DIR:Melowtronc_Standalone>" VERBATIM)
endif()

# ---------------------------------------------------------------------------
# Tools: they read the tapes from the source folder
function(mlt_tool name)
  juce_add_console_app(${name} PRODUCT_NAME "${name}")
  target_sources(${name} PRIVATE ${ARGN} ${MLT_APP} ${MLT_DSP})
  target_include_directories(${name} PRIVATE src)
  target_compile_definitions(${name} PRIVATE JucePlugin_Name="Melowtronc" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
      MLT_TAPE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tapes")
  target_link_libraries(${name} PRIVATE madronadsp juce::juce_audio_utils juce::juce_dsp
      juce::juce_recommended_config_flags)
endfunction()
mlt_tool(mlt_snapshot tools/snapshot.cpp) # the editor to PNG, without a host
mlt_tool(mlt_selftest tools/selftest.cpp) # presets, state, behaviour of the machine
target_compile_definitions(mlt_selftest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1) # lets the timers run
mlt_tool(mlt_render tools/render.cpp)     # factory sounds to WAV, levels, CPU

# The amplifiers against the ngspice references (no JUCE)
add_executable(mlt_validate tools/validate.cpp)
target_include_directories(mlt_validate PRIVATE src)
