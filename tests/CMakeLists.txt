include(FetchContent)

FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.17.0
    GIT_SHALLOW TRUE
    SYSTEM)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

include(GoogleTest)

add_executable(lilivy_core_tests
    core/mesh_test.cpp
    core/ring_size_test.cpp)

target_link_libraries(lilivy_core_tests PRIVATE lilivy::core GTest::gtest_main)
lilivy_set_warnings(lilivy_core_tests)

# One CTest test per executable keeps Valgrind runs cheap (one process).
add_test(NAME lilivy_core_tests COMMAND lilivy_core_tests)

add_executable(lilivy_geometry_tests
    geometry/box_test.cpp
    geometry/guarded_test.cpp
    geometry/tessellate_test.cpp)

# The tests reach into the layer's internal headers, and through them into
# OCCT: to throw a kernel exception through the boundary, and to move a shape.
target_include_directories(lilivy_geometry_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/geometry/src)
target_include_directories(lilivy_geometry_tests SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(lilivy_geometry_tests PRIVATE
    lilivy::geometry TKBRep TKMath TKernel GTest::gtest_main)
lilivy_set_warnings(lilivy_geometry_tests)

add_test(NAME lilivy_geometry_tests COMMAND lilivy_geometry_tests)
# OCCT from vcpkg uses its native allocator (calloc and free), which Valgrind
# sees. MMGT_OPT=0 matters only to a build that selects OCCT's FLEXIBLE memory
# manager, whose pooling would hide the kernel's memory: set here, as a guard
# against that, so every run of the test gets it, a local memcheck included.
set_tests_properties(lilivy_geometry_tests PROPERTIES ENVIRONMENT "MMGT_OPT=0")
