# Host (desktop) tests for the analysis core. Build and run from WSL/Linux:
#   cmake -S native-tests -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-host && ./build-host/pitchcore_tests
cmake_minimum_required(VERSION 3.22)
project(pitchcore_tests LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/cpp/core/PitchCore.cmake)

add_executable(pitchcore_tests
    TestMain.cpp
    Signals.cpp
    WavFile.cpp
    FramingTests.cpp
    DetectionTests.cpp
)
target_include_directories(pitchcore_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pitchcore_tests PRIVATE pitchcore)
target_compile_options(pitchcore_tests PRIVATE -Wall -Wextra)

# Stage dump for oracle comparison (see ../oracle/README.md)
add_executable(stage_dump StageDump.cpp WavFile.cpp)
target_include_directories(stage_dump PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(stage_dump PRIVATE pitchcore)
