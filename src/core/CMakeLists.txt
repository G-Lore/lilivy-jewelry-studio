# lilivy_core: geometry-independent domain logic (units, ring sizes, gems...).
# Must not depend on Qt or OpenCASCADE.

add_library(lilivy_core STATIC
    src/alloy.cpp
    src/camera.cpp
    src/colour.cpp
    src/command_line.cpp
    src/cutter.cpp
    src/facets.cpp
    src/frame.cpp
    src/gem.cpp
    src/gem_material.cpp
    src/gumball.cpp
    src/layer.cpp
    src/mat.cpp
    src/mesh.cpp
    src/message.cpp
    src/name.cpp
    src/pave.cpp
    src/pick.cpp
    src/ring_profile.cpp
    src/ring_size.cpp
    src/role.cpp
    src/setting.cpp
    src/snap.cpp
    src/spacing.cpp
    src/transform.cpp
    src/wireframe.cpp)
add_library(lilivy::core ALIAS lilivy_core)

target_include_directories(lilivy_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_compile_features(lilivy_core PUBLIC cxx_std_23)
lilivy_set_warnings(lilivy_core)
