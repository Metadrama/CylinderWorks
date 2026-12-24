add_library(engine_core STATIC
    camera.cpp
    shader_program.cpp
    gltf_model.cpp
    cold_start.cpp
    engine_core.cpp
    scene_renderer.cpp
)

# Keep the renderer's fast math, but preserve IEEE semantics in the cycle solver.
set_source_files_properties(cold_start.cpp PROPERTIES COMPILE_OPTIONS "-fno-fast-math")

target_include_directories(engine_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/../..
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_options(engine_core
    PRIVATE
        $<$<CONFIG:Release>:-Ofast>
        $<$<CONFIG:Debug>:-O0>
        -Wall
        -Wextra
        -Werror
        -Wno-unused-parameter
        -Wno-missing-field-initializers
)
