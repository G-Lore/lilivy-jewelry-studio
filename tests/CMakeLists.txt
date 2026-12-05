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
