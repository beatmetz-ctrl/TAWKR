cmake_minimum_required(VERSION 3.22)
project(TalkerLPC VERSION 0.9.4)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(TalkerLPC
    COMPANY_NAME "MeatTheBeat"
    PLUGIN_MANUFACTURER_CODE Mtbt
    PLUGIN_CODE Tlkr
    FORMATS VST3 Standalone
    PRODUCT_NAME "TAWKR"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

# Fonts (Google Fonts, OFL): Campana fuer den TAWKR-Titel, Barlow SemiCondensed
# SemiBold fuer alles Uebrige - eingebettet, damit die UI auf jedem Rechner
# identisch aussieht (keine Abhaengigkeit von installierten Schriften mehr).
# v0.9.1: tawkr.wav (gesprochenes "TAWKR", mono/44k1/16bit) fuer den
# Logo-Klick-Carrier-Test ist mit drin.
juce_add_binary_data(TalkerData SOURCES Source/fonts/Campana.otf
                                  Source/fonts/BarlowSemiCondensed-SemiBold.ttf
                                  Source/tawkr.wav)

target_sources(TalkerLPC PRIVATE
    Source/TalkerCore.h
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h)

target_compile_definitions(TalkerLPC PUBLIC
    JucePlugin_VersionString=\"0.9.4\"
    JucePlugin_VersionCode=0x090400
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(TalkerLPC
    PRIVATE
        juce::juce_audio_utils
        TalkerData
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# offline A/B renderer: renders one program's engine over a voice WAV file
add_executable(abrender test/abrender.cpp)
target_compile_features(abrender PRIVATE cxx_std_17)

# offline DSP regression tests (JUCE-free core)
add_executable(harness test/harness.cpp)
target_compile_features(harness PRIVATE cxx_std_17)
add_executable(stress test/stress.cpp)
target_compile_features(stress PRIVATE cxx_std_17)

# TEMP fonttest: pixel-exact header alignment check (v0.9.3 debugging)
juce_add_console_app(fonttest PRODUCT_NAME "fonttest")
target_sources(fonttest PRIVATE test/fonttest.cpp)
target_link_libraries(fonttest PRIVATE juce::juce_graphics juce::juce_events)
