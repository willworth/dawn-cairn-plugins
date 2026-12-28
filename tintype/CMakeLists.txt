project(Tintype VERSION 0.1.0 LANGUAGES C CXX)
dawn_plugin(Tintype Tntp instrument)
target_sources(Tintype PRIVATE Source/Plate.cpp Source/Import.cpp)
target_sources(tintype_render PRIVATE Source/Plate.cpp)
