# lilivy_render: what a render needs to know of a design's materials, and
# the scene handed to Blender (ADR028).
# Must not depend on geometry, ui, Qt or OpenCASCADE: only core and the
# standard library.

add_library(lilivy_render STATIC
    src/optics.cpp
    src/progress.cpp
    src/scene.cpp
    src/scene_files.cpp
    src/studio.cpp)
add_library(lilivy::render ALIAS lilivy_render)

target_include_directories(lilivy_render PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_compile_features(lilivy_render PUBLIC cxx_std_23)
target_link_libraries(lilivy_render PUBLIC lilivy::core)
lilivy_set_warnings(lilivy_render)
