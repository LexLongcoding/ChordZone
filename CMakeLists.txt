cmake_minimum_required(VERSION 3.22)
project(ChordZone VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(external/JUCE)

# Per-user VST3 folder (part of the VST3 spec on Windows, no admin rights needed)
set(CZ_VST3_DIR "$ENV{LOCALAPPDATA}/Programs/Common/VST3")

juce_add_plugin(ChordZone
    COMPANY_NAME            "ChordZone"
    PRODUCT_NAME            "Chord Zone"
    PLUGIN_MANUFACTURER_CODE Czne
    PLUGIN_CODE             Czn1
    FORMATS                 VST3 Standalone
    IS_SYNTH                TRUE
    NEEDS_MIDI_INPUT        TRUE
    NEEDS_MIDI_OUTPUT       TRUE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    NEEDS_WEBVIEW2          TRUE
    VST3_CATEGORIES         Instrument Generator
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_COPY_DIR           "${CZ_VST3_DIR}")

juce_add_binary_data(ChordZoneUI SOURCES
    Resources/ui.html
    Resources/fonts/PressStart2P-Regular.ttf
    Resources/fonts/ChakraPetch-Regular.ttf
    Resources/fonts/ChakraPetch-SemiBold.ttf
    Resources/fonts/ChakraPetch-Bold.ttf)

target_sources(ChordZone PRIVATE
    Source/Theory.cpp
    Source/PianoSynth.cpp
    Source/Engine.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(ChordZone PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(ChordZone
    PRIVATE
        ChordZoneUI
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Offline engine tests: cmake --build build --config Release --target ChordZoneTest
juce_add_console_app(ChordZoneTest PRODUCT_NAME "ChordZoneTest")
target_sources(ChordZoneTest PRIVATE Tests/EngineTest.cpp Source/Theory.cpp Source/PianoSynth.cpp Source/Engine.cpp)
target_compile_definitions(ChordZoneTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(ChordZoneTest PRIVATE juce::juce_audio_basics juce::juce_dsp juce::juce_recommended_config_flags)
