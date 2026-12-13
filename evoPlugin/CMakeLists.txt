cmake_minimum_required(VERSION 3.22)
project(EvoPlugin VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

add_subdirectory(libs/JUCE)

# ---------------------------------------------------------------------------
# Mutable Instruments (stmlib / plaits / braids) – used as source, desktop build
# Plaits (macro oscillator engines of osc 3/4) is a library of its own: its
# resources.cc must not share an archive with the braids one.
file(GLOB_RECURSE PLAITS_SOURCES CONFIGURE_DEPENDS libs/eurorack/plaits/dsp/*.cc)
list(FILTER PLAITS_SOURCES EXCLUDE REGEX ".*/plaits/dsp/voice\\.cc$")
add_library(plaits STATIC
    ${PLAITS_SOURCES}
    libs/eurorack/plaits/resources.cc
    libs/eurorack/stmlib/utils/random.cc
    libs/eurorack/stmlib/dsp/atan.cc)
target_include_directories(plaits PUBLIC libs/eurorack)
target_compile_definitions(plaits PUBLIC TEST=1)
target_compile_options(plaits PRIVATE -w -O2)
set_target_properties(plaits PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(mutable STATIC
    libs/eurorack/stmlib/dsp/units.cc
    libs/eurorack/braids/resources.cc)
target_include_directories(mutable PUBLIC libs/eurorack)
target_compile_definitions(mutable PUBLIC TEST=1)
set_target_properties(mutable PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(mutable PUBLIC plaits)

# ---------------------------------------------------------------------------
# madronalib: header-only DSP, MTS-ESP client, Surge tuning-library (Scala)
add_library(madronadsp STATIC
    libs/madronalib/source/app/MLMTSClient.cpp
    libs/madronalib/external/mts-esp/libMTSClient.cpp)
target_include_directories(madronadsp PUBLIC
    libs/madronalib/source/DSP
    libs/madronalib/source/app
    libs/madronalib/external/mts-esp
    libs/madronalib/external/tuning-library)
set_target_properties(madronadsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
juce_add_plugin(EvoPlugin
    COMPANY_NAME "RNODE"
    BUNDLE_ID com.evoPlugin.EvoPlugin
    PLUGIN_MANUFACTURER_CODE Evop
    PLUGIN_CODE Evo1
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "EvoPlugin"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Synth)

target_sources(EvoPlugin PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/EvoUi.cpp src/ui/TuningPanel.cpp
    src/PresetManager.cpp
    src/dsp/EvolverEngine.cpp
    src/dsp/Voice.cpp
    src/dsp/Params.cpp
    src/dsp/Tuning.cpp
    src/dsp/MacroOsc.cpp)

target_include_directories(EvoPlugin PRIVATE src)

target_compile_definitions(EvoPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(EvoPlugin
    PRIVATE
        mutable
        madronadsp
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Offline renderer: renders test patches to WAV to compare with assets/
set(EVO_DSP src/dsp/EvolverEngine.cpp src/dsp/Voice.cpp src/dsp/Params.cpp src/dsp/Tuning.cpp src/dsp/MacroOsc.cpp)
add_executable(evo_render tools/render.cpp ${EVO_DSP})
target_include_directories(evo_render PRIVATE src)
target_link_libraries(evo_render PRIVATE mutable madronadsp)

# Analog warmth bench (CPU, bit-exact checksums)
add_executable(evo_warmbench tools/warmbench.cpp ${EVO_DSP})
target_include_directories(evo_warmbench PRIVATE src)
target_link_libraries(evo_warmbench PRIVATE mutable madronadsp)

# Filter / level measurements
add_executable(evo_filtertest tools/filtertest.cpp ${EVO_DSP})
target_include_directories(evo_filtertest PRIVATE src)
target_link_libraries(evo_filtertest PRIVATE mutable madronadsp)

# Editor snapshot tool (renders the UI to PNG without a host)
juce_add_console_app(evo_snapshot PRODUCT_NAME "evo_snapshot")
target_sources(evo_snapshot PRIVATE tools/snapshot.cpp src/PluginProcessor.cpp src/PluginEditor.cpp
    src/ui/EvoUi.cpp src/ui/TuningPanel.cpp src/PresetManager.cpp ${EVO_DSP})
target_include_directories(evo_snapshot PRIVATE src)
target_compile_definitions(evo_snapshot PRIVATE JucePlugin_Name="EvoPlugin" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(evo_snapshot PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Preset / program change self test
juce_add_console_app(evo_presettest PRODUCT_NAME "evo_presettest")
target_sources(evo_presettest PRIVATE tools/presettest.cpp src/PluginProcessor.cpp src/PluginEditor.cpp
    src/ui/EvoUi.cpp src/ui/TuningPanel.cpp src/PresetManager.cpp ${EVO_DSP})
target_include_directories(evo_presettest PRIVATE src)
target_compile_definitions(evo_presettest PRIVATE JucePlugin_Name="EvoPlugin" JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(evo_presettest PRIVATE mutable madronadsp juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)

# Banks / programs through a real VST3 host layer
juce_add_console_app(evo_vst3_check PRODUCT_NAME "evo_vst3_check")
target_sources(evo_vst3_check PRIVATE tools/vst3_bank_check.cpp src/PresetManager.cpp ${EVO_DSP})
target_include_directories(evo_vst3_check PRIVATE src)
target_compile_definitions(evo_vst3_check PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=0 JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(evo_vst3_check PRIVATE mutable madronadsp juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags)
