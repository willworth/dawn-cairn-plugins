# One integration lab for the three processors. It can also open a built VST3
# from an arbitrary path, without registering it or copying it to a system folder.
add_executable(dawn_lab
    Lab.cpp Listen.cpp
    ../Processor.cpp ../Panel.cpp
    ../../tintype/Source/Tintype.cpp ../../tintype/Source/Plate.cpp ../../tintype/Source/Import.cpp ../../tintype/Source/Panel.cpp
    ../../afterword/Source/Afterword.cpp ../../afterword/Source/Panel.cpp
    ../../patter/Source/Patter.cpp ../../patter/Source/Midi.cpp ../../patter/Source/Panel.cpp)
target_include_directories(dawn_lab PRIVATE .. ../..)
target_compile_definitions(dawn_lab PRIVATE DAWN_LAB=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(dawn_lab PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_test(NAME dawn_sessions COMMAND dawn_lab)
set_tests_properties(dawn_sessions PROPERTIES FAIL_REGULAR_EXPRESSION
    "JUCE Assertion failure;Leaked objects detected")

# The see-through teaching effects have their own lab, with moving pictures to check.
add_executable(glass_lab
    GlassLab.cpp
    ../Processor.cpp ../Panel.cpp
    ../../pressglass/Source/Pressglass.cpp ../../pressglass/Source/Panel.cpp
    ../../roomglass/Source/Roomglass.cpp ../../roomglass/Source/Panel.cpp
    ../../bandglass/Source/Bandglass.cpp ../../bandglass/Source/Panel.cpp)
target_include_directories(glass_lab PRIVATE .. ../..)
target_compile_definitions(glass_lab PRIVATE DAWN_LAB=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(glass_lab PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
add_test(NAME glass_sessions COMMAND glass_lab)
set_tests_properties(glass_sessions PROPERTIES FAIL_REGULAR_EXPRESSION
    "JUCE Assertion failure;Leaked objects detected")

if(APPLE)
    add_executable(dawn_au AudioUnitProbe.cpp)
    target_link_libraries(dawn_au PRIVATE "-framework AudioToolbox" "-framework CoreFoundation")
endif()
