# lilivy_geometry: the only code that calls OpenCASCADE. No kernel type and
# no kernel exception leaves it: OCCT is linked PRIVATE, no header under
# include/ includes an OCCT header, and every kernel call goes through
# detail::guarded (src/guarded.hpp). It is also the only code that calls
# openNURBS, for Rhino .3dm files, under the same rule: linked PRIVATE, and
# included only through src/rhino_include.hpp (ADR026); and Manifold, the mesh
# library that checks and unites an imported mesh's shells, likewise, through
# src/manifold_mesh.hpp (ADR027).

add_library(lilivy_geometry STATIC
    src/boolean.cpp
    src/box.cpp
    src/box_tree.cpp
    src/creases.cpp
    src/curves.cpp
    src/cutter.cpp
    src/display.cpp
    src/edit.cpp
    src/file_path.cpp
    src/expansion.cpp
    src/fillet.cpp
    src/head.cpp
    src/gem.cpp
    src/import_check.cpp
    src/interchange.cpp
    src/interrupt.cpp
    src/manifold_mesh.cpp
    src/mesh_import.cpp
    src/mesh_rims.cpp
    src/mesh_winding.cpp
    src/model.cpp
    src/native.cpp
    src/overlap.cpp
    src/polyhedron_solid.cpp
    src/primitives.cpp
    src/print.cpp
    src/profile.cpp
    src/profile_wire.cpp
    src/progress.cpp
    src/render_mesh.cpp
    src/replace_file.cpp
    src/rhino_brep.cpp
    src/rhino_nurbs.cpp
    src/rhino_out.cpp
    src/rhino_out_face.cpp
    src/rhino_out_nurbs.cpp
    src/rhino_out_span.cpp
    src/rhino_sew.cpp
    src/rhino_reader.cpp
    src/rhino_session.cpp
    src/rhino_writer.cpp
    src/ring.cpp
    src/setting.cpp
    src/shape.cpp
    src/slices.cpp
    src/step_placements.cpp
    src/surface.cpp
    src/surface_folds.cpp
    src/sweep.cpp
    src/tessellate.cpp
    src/thin_metal.cpp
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
    PRIVATE nlohmann_json::nlohmann_json unofficial::opennurbs::opennurbs manifold::manifold
        TKDESTEP TKDESTL TKXCAF TKLCAF TKXSBase TKDE TKFillet TKBO TKBool TKShHealing TKOffset TKPrim TKMesh TKTopAlgo TKBRep TKGeomAlgo TKGeomBase TKG3d TKMath TKernel)

target_compile_features(lilivy_geometry PUBLIC cxx_std_23)
lilivy_set_warnings(lilivy_geometry)

# Under the asan preset the reader of untrusted documents carries libFuzzer's
# coverage, so that the fuzz target (tests/fuzz, ADR021) can follow its
# branches; the sanitizer runtime every asan binary links provides the hooks.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC AND "address" IN_LIST LILIVY_SANITIZERS)
    set_source_files_properties(src/native.cpp PROPERTIES
        COMPILE_OPTIONS -fsanitize=fuzzer-no-link)
endif()

# nlohmann-json 3.12.0 under C++23: binary_reader.hpp returns from inside
# `if constexpr` branches and goes on after them, which MSVC reports as
# unreachable code (C4702, a code-generation warning that the /external
# options do not silence) wherever sax_parse is instantiated, as it is
# here. Off for this one source, on MSVC only; GCC and Clang check it.
if(MSVC)
    set_source_files_properties(src/native.cpp PROPERTIES COMPILE_OPTIONS /wd4702)
endif()
