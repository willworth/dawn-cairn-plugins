project(Spyglass VERSION 0.1.0 LANGUAGES C CXX)
dawn_plugin(Spyglass Spgl Analyzer audio)
target_sources(Spyglass PRIVATE Source/Records.cpp)
dawn_glass_lab(Spyglass Source/Records.cpp)
