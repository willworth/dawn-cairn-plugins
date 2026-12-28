project(Spool VERSION 0.1.0 LANGUAGES C CXX)

juce_add_plugin(Spool
    COMPANY_NAME "Will Worth"
    COMPANY_WEBSITE "https://dawncairn.studio"
    COMPANY_COPYRIGHT "Copyright 2026 Will Worth"
    BUNDLE_ID "music.willworth.spool"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${INSTALL_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE WWrt
    PLUGIN_CODE Spol
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Spool needs your audio input so it can record your instrument or voice onto its tape loops."
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Spool"
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
)

target_sources(Spool
    PRIVATE
        Source/SpoolEngine.cpp
        Source/SpoolPresets.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
)

target_include_directories(Spool
    PRIVATE
        Source
)

target_compile_definitions(Spool
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(Spool
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Offline tape verifier + stereo WAV demo renderer
add_executable(spool_render
    tests/spool_render.cpp
    Source/SpoolEngine.cpp
    Source/SpoolPresets.cpp
)

target_include_directories(spool_render
    PRIVATE
        Source
)

target_link_libraries(spool_render
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_dsp
)

target_compile_definitions(spool_render
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
)

# Offscreen UI screenshot verifier
add_executable(spool_snapshot
    tests/spool_snapshot.cpp
    Source/SpoolEngine.cpp
    Source/SpoolPresets.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_include_directories(spool_snapshot
    PRIVATE
        Source
)

target_link_libraries(spool_snapshot
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
)

target_compile_definitions(spool_snapshot
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JucePlugin_Name="Spool"
)
