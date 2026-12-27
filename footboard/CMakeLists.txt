project(Footboard VERSION 0.2.0 LANGUAGES C CXX)

juce_add_plugin(Footboard
    COMPANY_NAME "Will Worth"
    COMPANY_WEBSITE "https://dawncairn.studio"
    COMPANY_COPYRIGHT "Copyright 2026 Will Worth"
    BUNDLE_ID "music.willworth.footboard"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${INSTALL_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE WWrt
    PLUGIN_CODE Ftbd
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Footboard"
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
)

target_sources(Footboard
    PRIVATE
        Source/FootboardEngine.cpp
        Source/FootboardPresets.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
)

target_include_directories(Footboard
    PRIVATE
        Source
)

target_compile_definitions(Footboard
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(Footboard
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Offline DSP & groove verifier + stereo WAV demo renderer
add_executable(footboard_render
    tests/footboard_render.cpp
    Source/FootboardEngine.cpp
    Source/FootboardPresets.cpp
)

target_include_directories(footboard_render
    PRIVATE
        Source
)

target_link_libraries(footboard_render
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_dsp
)

target_compile_definitions(footboard_render
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
)

# Offscreen UI screenshot verifier
add_executable(footboard_snapshot
    tests/footboard_snapshot.cpp
    Source/FootboardEngine.cpp
    Source/FootboardPresets.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_include_directories(footboard_snapshot
    PRIVATE
        Source
)

target_link_libraries(footboard_snapshot
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
)

target_compile_definitions(footboard_snapshot
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JucePlugin_Name="Footboard"
)
