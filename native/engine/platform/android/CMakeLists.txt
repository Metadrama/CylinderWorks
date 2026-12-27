cmake_minimum_required(VERSION 3.18.1)

project(engine_renderer LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../core ${CMAKE_CURRENT_BINARY_DIR}/engine_core)

add_library(engine_renderer SHARED
    engine_renderer.cpp
    audio_output.cpp
    egl_context.cpp
    jni_bridge.cpp
)

target_include_directories(engine_renderer
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)

target_compile_options(engine_renderer
    PRIVATE
        $<$<CONFIG:Release>:-Ofast>
        $<$<CONFIG:Debug>:-O0>
        # Control validation (clamped configuration, finite health inputs)
        # needs IEEE checks even in Release.
        -fno-fast-math
        -Wall
        -Wextra
        -Werror
        -Wno-unused-parameter
        -Wno-missing-field-initializers
)

find_library(log-lib log)
find_library(android-lib android)
find_library(aaudio-lib aaudio)
find_library(egl-lib EGL)
find_library(gles-lib GLESv3)

find_library(cpp_shared c++_shared)
set(runtime_lib ${cpp_shared})

if (NOT runtime_lib)
    set(runtime_lib c++_shared)
endif()

target_link_libraries(engine_renderer
    PRIVATE
        engine_core
        ${log-lib}
        ${android-lib}
        ${aaudio-lib}
        ${egl-lib}
        ${gles-lib}
        ${runtime_lib}
)
