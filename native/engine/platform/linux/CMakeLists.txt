# Desktop host for the CylinderWorks renderer.
#
# Builds as a static library that the Linux runner links, so the Flutter C API
# symbols resolve against the same libflutter_linux_gtk the runner already uses.
add_library(cw_desktop_host STATIC
    desktop_host.cpp
)

target_include_directories(cw_desktop_host
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../..
        ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)

target_compile_options(cw_desktop_host
    PRIVATE
        $<$<CONFIG:Release>:-O3>
        -fno-fast-math
        -Wall
        -Wextra
        -Werror
        -Wno-unused-parameter
        -Wno-missing-field-initializers
)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../core ${CMAKE_CURRENT_BINARY_DIR}/engine_core)

find_library(cw_egl_lib EGL REQUIRED)
find_library(cw_gles_lib GLESv2 REQUIRED)

target_link_libraries(cw_desktop_host
    PUBLIC
        engine_core
        flutter
        ${cw_egl_lib}
        ${cw_gles_lib}
)
