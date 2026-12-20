add_library(engine_core STATIC
    camera.cpp
    grid_plane.cpp
    shader_program.cpp
    gltf_model.cpp
    engine_core.cpp
    scene_renderer.cpp
)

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
