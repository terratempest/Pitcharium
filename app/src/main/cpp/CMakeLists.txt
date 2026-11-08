cmake_minimum_required(VERSION 3.22.1)

project(pitcharium LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- Platform-independent analysis core (also built on the host for tests) ----
include(${CMAKE_CURRENT_SOURCE_DIR}/core/PitchCore.cmake)

# ---- Shaders: GLSL -> SPIR-V -> embedded C++ headers ----
find_program(GLSLC glslc
    HINTS "${ANDROID_NDK}/shader-tools/${ANDROID_HOST_TAG}"
    REQUIRED)

set(SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android/shaders)
set(SHADER_OUT ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT})
set(SHADER_HEADERS)
foreach(SHADER spectrogram.vert spectrogram.frag geometry.vert geometry.frag)
    string(REPLACE "." "_" SHADER_ID ${SHADER})
    set(SPV ${SHADER_OUT}/${SHADER}.spv)
    set(HDR ${SHADER_OUT}/${SHADER_ID}.h)
    add_custom_command(
        OUTPUT ${HDR}
        COMMAND ${GLSLC} -O --target-env=vulkan1.0 -o ${SPV} ${SHADER_DIR}/${SHADER}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${SPV} -DOUTPUT=${HDR} -DSYMBOL=k_${SHADER_ID}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/android/EmbedSpirv.cmake
        DEPENDS ${SHADER_DIR}/${SHADER} ${CMAKE_CURRENT_SOURCE_DIR}/android/EmbedSpirv.cmake
        COMMENT "Compiling shader ${SHADER}")
    list(APPEND SHADER_HEADERS ${HDR})
endforeach()
add_custom_target(pitcharium_shaders DEPENDS ${SHADER_HEADERS})

# ---- Android app library ----
# Oboe comes from the com.google.oboe:oboe Gradle dependency via Prefab.
find_package(oboe REQUIRED CONFIG)

add_library(pitcharium SHARED
    android/JniBridge.cpp
    android/Engine.cpp
    android/MicInput.cpp
    android/VulkanRenderer.cpp
    android/StrokeFont.cpp
    android/NoteNames.cpp
    android/SpectrogramOverlay.cpp
    android/RadialScene.cpp
)
add_dependencies(pitcharium pitcharium_shaders)
target_include_directories(pitcharium PRIVATE android ${SHADER_OUT})
target_compile_options(pitcharium PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_compile_definitions(pitcharium PRIVATE VK_USE_PLATFORM_ANDROID_KHR)

target_link_libraries(pitcharium
    pitchcore
    oboe::oboe
    vulkan
    android
    log
)
