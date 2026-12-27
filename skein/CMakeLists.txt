project(Skein VERSION 0.3.0 LANGUAGES C CXX)

juce_add_plugin(Skein
    COMPANY_NAME "Will Worth"
    COMPANY_WEBSITE "https://dawncairn.studio"
    COMPANY_COPYRIGHT "Copyright 2026 Will Worth"
    BUNDLE_ID "music.willworth.skein"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${INSTALL_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE WWrt
    PLUGIN_CODE Skei
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Skein"
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
)

target_sources(Skein
    PRIVATE
        Source/SkeinEngine.cpp
        Source/SkeinPresets.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
)

target_include_directories(Skein
    PRIVATE
        Source
)

target_compile_definitions(Skein
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(Skein
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Standalone offline DSP test & WAV demo renderer (no GUI needed, fast verification)
add_executable(skein_render
    tests/skein_render.cpp
    Source/SkeinEngine.cpp
    Source/SkeinPresets.cpp
)

target_include_directories(skein_render
    PRIVATE
        Source
)

target_link_libraries(skein_render
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_dsp
)

target_compile_definitions(skein_render
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
)

# Offscreen UI screenshot renderer for visual layout verification
add_executable(skein_snapshot
    tests/skein_snapshot.cpp
    Source/SkeinEngine.cpp
    Source/SkeinPresets.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_include_directories(skein_snapshot
    PRIVATE
        Source
)

target_link_libraries(skein_snapshot
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
)

target_compile_definitions(skein_snapshot
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JucePlugin_Name="Skein"
)

# Companion Audio Effect plugin: Skein Resonator (live guitar / viola / vocal sympathetic harp FX)
juce_add_plugin(SkeinResonator
    COMPANY_NAME "Will Worth"
    COMPANY_WEBSITE "https://dawncairn.studio"
    COMPANY_COPYRIGHT "Copyright 2026 Will Worth"
    BUNDLE_ID "music.willworth.skein.resonator"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${INSTALL_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE WWrt
    PLUGIN_CODE SkRx
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Skein Resonator needs your audio input so it can play along with your instrument or voice."
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Skein Resonator"
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
)

target_sources(SkeinResonator
    PRIVATE
        Source/ResonatorEngine.cpp
        Source/ResonatorPresets.cpp
        Source/ResonatorProcessor.cpp
        Source/ResonatorEditor.cpp
)

target_include_directories(SkeinResonator
    PRIVATE
        Source
)

target_compile_definitions(SkeinResonator
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
)

target_link_libraries(SkeinResonator
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Offline FX verifier & dry/wet WAV renderer for Skein Resonator
add_executable(resonator_render
    tests/resonator_render.cpp
    Source/ResonatorEngine.cpp
    Source/ResonatorPresets.cpp
)

target_include_directories(resonator_render
    PRIVATE
        Source
)

target_link_libraries(resonator_render
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_dsp
)

target_compile_definitions(resonator_render
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
)

# Offscreen UI screenshot renderer for Skein Resonator
add_executable(resonator_snapshot
    tests/resonator_snapshot.cpp
    Source/ResonatorEngine.cpp
    Source/ResonatorPresets.cpp
    Source/ResonatorProcessor.cpp
    Source/ResonatorEditor.cpp
)

target_include_directories(resonator_snapshot
    PRIVATE
        Source
)

target_link_libraries(resonator_snapshot
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
)

target_compile_definitions(resonator_snapshot
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JucePlugin_Name="Skein Resonator"
)
