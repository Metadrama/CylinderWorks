add_library(engine_core STATIC
    camera.cpp
    shader_program.cpp
    grid_plane.cpp
    gltf_model.cpp
    parametric_2t.cpp
    cold_start.cpp
    engine_audio.cpp
    engine_core.cpp
    scene_renderer.cpp
)

# Preserve IEEE checks on throttle demand, configured inputs, geometry and
# frame timing as well as solver inputs; -Ofast assumes finite values.
set_source_files_properties(cold_start.cpp engine_core.cpp scene_renderer.cpp
    engine_audio.cpp gltf_model.cpp parametric_2t.cpp grid_plane.cpp
    PROPERTIES COMPILE_OPTIONS "-fno-fast-math")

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
