project(Whittle VERSION 0.2.0 LANGUAGES C CXX)

dawn_plugin(Whittle Whtl instrument ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Whittle.svg")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS Whittle.svg)
target_sources(Whittle PRIVATE Source/Bank.cpp Source/Compare.cpp Source/Plugin.cpp
                               Source/Bridge.cpp Source/Tutor.cpp)
if(APPLE)
    foreach(format IN ITEMS VST3 AU Standalone)
        # Keep the exported host entry points. Drop the local symbol table
        # from release bundles only, before JUCE applies its ad-hoc signature.
        target_link_options(Whittle_${format} PRIVATE "$<$<CONFIG:Release>:LINKER:-x,-S>")
    endforeach()
endif()
target_sources(whittle_render PRIVATE Source/Bank.cpp Source/Compare.cpp)

# Compile the exact same engine into all offline tools, without a plug-in host.
foreach(tool IN ITEMS match stress)
    add_executable(whittle_${tool} tests/whittle_${tool}.cpp Source/Whittle.cpp Source/Bank.cpp Source/Compare.cpp)
    target_include_directories(whittle_${tool} PRIVATE Source ../common)
    target_compile_options(whittle_${tool} PRIVATE -Wall -Wextra -Wpedantic)
endforeach()
add_test(NAME whittle_comparison COMMAND whittle_match)
add_executable(whittle_listen tests/whittle_listen.cpp Source/Whittle.cpp)
target_include_directories(whittle_listen PRIVATE Source ../common)
add_test(NAME whittle_listening_examples COMMAND whittle_listen)

add_executable(whittle_cli tools/WhittleCLI.cpp Source/Whittle.cpp Source/Compare.cpp Source/Bank.cpp Source/Bridge.cpp)
target_link_libraries(whittle_cli PRIVATE juce::juce_core juce::juce_recommended_config_flags)
target_compile_definitions(whittle_cli PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    WHITTLE_VERSION_STRING="${PROJECT_VERSION}")
target_include_directories(whittle_cli PRIVATE Source ../common)
set_target_properties(whittle_cli PROPERTIES OUTPUT_NAME whittle RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
add_test(NAME whittle_cli_check COMMAND whittle_cli self-test)

# Link the test rig to the actual shared code, including the editor and its
# native resources. No window is shown and no real audio device is required.
add_executable(whittle_session tests/whittle_session.cpp)
target_include_directories(whittle_session PRIVATE Source ../common "${JUCE_SOURCE_DIR}/modules")
target_link_libraries(whittle_session PRIVATE Whittle)
target_compile_definitions(whittle_session PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
add_dependencies(whittle_session whittle_cli)
add_test(NAME whittle_lessons COMMAND whittle_session --cli $<TARGET_FILE:whittle_cli>)
set_tests_properties(whittle_lessons whittle_cli_check PROPERTIES
    FAIL_REGULAR_EXPRESSION "JUCE Assertion failure;Leaked objects detected")

# Post-install checks use the registered AU and the user's installed VST3.
# This host is never linked into the product or run as part of a normal build.
if(APPLE)
    add_executable(whittle_host EXCLUDE_FROM_ALL tests/whittle_host.cpp Source/Whittle.cpp Source/Bank.cpp)
    target_include_directories(whittle_host PRIVATE Source ../common)
    target_compile_definitions(whittle_host PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1
        JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(whittle_host PRIVATE juce::juce_audio_processors_headless juce::juce_recommended_config_flags)

    # Native AU view, without a DAW or a visible window.
    add_executable(whittle_cocoa EXCLUDE_FROM_ALL tests/whittle_cocoa.mm Source/Bank.cpp)
    set_source_files_properties(tests/whittle_cocoa.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_include_directories(whittle_cocoa PRIVATE Source ../common)
    target_compile_options(whittle_cocoa PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(whittle_cocoa PRIVATE "-framework Cocoa" "-framework AudioToolbox" "-framework AudioUnit")
endif()
