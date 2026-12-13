cmake_minimum_required(VERSION 3.22)
project(AcousnrSynth VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../evoPlugin/libs/JUCE" CACHE PATH "JUCE source directory")
add_subdirectory("${JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
juce_add_plugin(AcousnrSynth
    COMPANY_NAME RNODE BUNDLE_ID audio.rnode.acousnr
    PLUGIN_MANUFACTURER_CODE Rnod PLUGIN_CODE Acsn
    PRODUCT_NAME "Acousnr" FORMATS AU VST3 Standalone
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE VST3_CATEGORIES Instrument Drum)
target_sources(AcousnrSynth PRIVATE src/Processor.cpp)
target_compile_definitions(AcousnrSynth PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(AcousnrSynth PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)

if(APPLE)
    foreach(format AU Standalone)
        add_custom_command(TARGET AcousnrSynth_${format} POST_BUILD
            COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:AcousnrSynth_${format}>"
            VERBATIM)
    endforeach()
endif()
