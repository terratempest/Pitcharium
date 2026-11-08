# Defines the `pitchcore` static library. Shared by the Android build and the host tests.
set(PITCHCORE_DIR ${CMAKE_CURRENT_LIST_DIR})
set(PFFFT_DIR ${PITCHCORE_DIR}/../third_party/pffft)

add_library(pitchcore STATIC
    ${PITCHCORE_DIR}/AnalysisSettings.cpp
    ${PITCHCORE_DIR}/CaptureFramer.cpp
    ${PITCHCORE_DIR}/WorkerPool.cpp
    ${PITCHCORE_DIR}/SpectrogramHistory.cpp
    ${PITCHCORE_DIR}/ReassignedSpectrum.cpp
    ${PITCHCORE_DIR}/DetectorTables.cpp
    ${PITCHCORE_DIR}/FrameAnalyzer.cpp
    ${PITCHCORE_DIR}/NoteTracker.cpp
    ${PFFFT_DIR}/pffft.c
)
target_include_directories(pitchcore PUBLIC ${PITCHCORE_DIR} ${PFFFT_DIR})
set_target_properties(pitchcore PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(pitchcore PUBLIC cxx_std_20)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(pitchcore PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra>
        -O3 -ffast-math -fno-finite-math-only)
endif()
find_package(Threads REQUIRED)
target_link_libraries(pitchcore PUBLIC Threads::Threads)
if(NOT ANDROID AND NOT WIN32)
    target_link_libraries(pitchcore PUBLIC m)
endif()
