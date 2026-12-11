# lilivy_geometry: the only code that calls OpenCASCADE. No kernel type and
# no kernel exception leaves it: OCCT is linked PRIVATE, no header under
# include/ includes an OCCT header, and every kernel call goes through
# detail::guarded (src/guarded.hpp).

add_library(lilivy_geometry STATIC
    src/boolean.cpp
    src/box.cpp
    src/curves.cpp
    src/display.cpp
    src/edit.cpp
    src/fillet.cpp
    src/import_check.cpp
    src/interchange.cpp
    src/model.cpp
    src/primitives.cpp
    src/shape.cpp
    src/sweep.cpp
    src/tessellate.cpp
    src/transform.cpp)
add_library(lilivy::geometry ALIAS lilivy_geometry)

target_include_directories(lilivy_geometry
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

# OCCT's targets carry no include directories of their own. SYSTEM, because
# its headers are not written for our warning set, which is an error here.
target_include_directories(lilivy_geometry SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})

target_link_libraries(lilivy_geometry
    PUBLIC lilivy::core
    PRIVATE TKDESTEP TKDESTL TKXCAF TKLCAF TKXSBase TKDE TKFillet TKBO TKBool TKShHealing TKOffset TKPrim TKMesh TKTopAlgo TKBRep TKGeomAlgo TKGeomBase TKG3d TKMath TKernel)

target_compile_features(lilivy_geometry PUBLIC cxx_std_23)
lilivy_set_warnings(lilivy_geometry)
