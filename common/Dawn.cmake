# One bundle identity per instrument. This helper never copies builds into a DAW
# unless the existing, opt-in INSTALL_AFTER_BUILD flag is set.
# The audio flag selects an insert with no MIDI. Pass through JUCE options such as ICON_BIG.
function(dawn_plugin product code kind)
    cmake_parse_arguments(PARSE_ARGV 3 plugin "audio" "" "")
    string(TOLOWER "${product}" slug)
    set(midi TRUE)
    if(kind STREQUAL "instrument")
        set(synth TRUE)
        set(au kAudioUnitType_MusicDevice)
        set(vst Instrument Synth)
    else()
        set(synth FALSE)
        set(au kAudioUnitType_MusicEffect)
        set(vst Fx ${kind})
        set(input MICROPHONE_PERMISSION_ENABLED TRUE MICROPHONE_PERMISSION_TEXT
            "${product} uses the audio input you choose to process your instrument, voice or taps.")
        if(plugin_audio)
            set(au kAudioUnitType_Effect)
            set(midi FALSE)
        endif()
    endif()

    juce_add_plugin(${product}
        COMPANY_NAME "Will Worth"
        COMPANY_WEBSITE "https://dawncairn.studio"
        COMPANY_COPYRIGHT "Copyright 2026 Will Worth"
        BUNDLE_ID "music.willworth.${slug}"
        IS_SYNTH ${synth}
        NEEDS_MIDI_INPUT ${midi}
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD ${INSTALL_AFTER_BUILD}
        PLUGIN_MANUFACTURER_CODE WWrt
        PLUGIN_CODE ${code}
        FORMATS AU VST3 Standalone
        PRODUCT_NAME "${product}"
        AU_MAIN_TYPE ${au}
        VST3_CATEGORIES ${vst}
        ${input}
        ${plugin_UNPARSED_ARGUMENTS})

    target_sources(${product} PRIVATE Source/${product}.cpp Source/Panel.cpp
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Panel.cpp ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Processor.cpp)
    target_include_directories(${product} PRIVATE Source ${CMAKE_CURRENT_FUNCTION_LIST_DIR})
    target_compile_definitions(${product} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)
    target_link_libraries(${product} PRIVATE juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

    # No GUI runtime or audio hardware required for exercising the engines.
    add_executable(${slug}_render tests/${slug}_render.cpp Source/${product}.cpp)
    target_include_directories(${slug}_render PRIVATE Source ${CMAKE_CURRENT_FUNCTION_LIST_DIR})
    target_compile_options(${slug}_render PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME ${slug}_sound COMMAND ${slug}_render)
endfunction()

# A headless panel lab for one see-through effect, written against tests/GlassLab.h.
# It builds <slug>_lab from the plugin's own engine, panel and tests/<slug>_lab.cpp,
# and ctest runs it as <slug>_panel. Name any further sources after the product.
function(dawn_glass_lab product)
    string(TOLOWER "${product}" slug)
    set(common ${CMAKE_CURRENT_FUNCTION_LIST_DIR})
    add_executable(${slug}_lab tests/${slug}_lab.cpp Source/${product}.cpp Source/Panel.cpp ${ARGN}
        ${common}/Processor.cpp ${common}/Panel.cpp)
    target_include_directories(${slug}_lab PRIVATE Source ${common} ${common}/tests ${common}/..)
    target_compile_definitions(${slug}_lab PRIVATE DAWN_LAB=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(${slug}_lab PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
    add_test(NAME ${slug}_panel COMMAND ${slug}_lab)
    set_tests_properties(${slug}_panel PROPERTIES FAIL_REGULAR_EXPRESSION
        "JUCE Assertion failure;Leaked objects detected")
endfunction()
