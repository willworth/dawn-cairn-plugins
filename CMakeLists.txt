cmake_minimum_required(VERSION 3.22)
# Must come before project(), or CMake silently targets the macOS version of this Mac.
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS deployment version")

project(DawnCairnPlugins LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(INSTALL_AFTER_BUILD "Copy plugins into ~/Library/Audio/Plug-Ins after building" OFF)

# To use a JUCE checkout you already have, pass -DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG e929d107f59a7d14d826236bbe66fcc4ee46fdc8 # 8.0.18-security
)
FetchContent_MakeAvailable(JUCE)

add_subdirectory(skein)
add_subdirectory(footboard)
add_subdirectory(spool)

enable_testing()
include(common/Dawn.cmake)
add_subdirectory(tintype)
add_subdirectory(afterword)
add_subdirectory(patter)
add_subdirectory(pressglass)
add_subdirectory(roomglass)
add_subdirectory(bandglass)
add_subdirectory(spyglass)
add_subdirectory(burnglass)
add_subdirectory(sandglass)
add_subdirectory(whittle)

add_subdirectory(common/tests)
