cmake_minimum_required(VERSION 3.28)

# Before project(), which already writes CMakeCache.txt and CMakeFiles/
# into the binary directory — the source tree, in an in-source build.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Use a CMake preset.")
endif()

project(LilivyJewelryStudio
    VERSION 0.1.0
    DESCRIPTION "Free and open-source desktop CAD for jewelry design"
    HOMEPAGE_URL "https://github.com/G-Lore/lilivy-jewelry-studio"
    LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Language standard: C++23 (needed for std::expected). No compiler extensions.
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# No C++20 modules are used. Without this, CMake scans every source for
# module dependencies and Clang builds fail when clang-scan-deps is absent.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")
include(CompilerWarnings)
include(Sanitizers)

option(LILIVY_BUILD_TESTS "Build the unit tests" ON)
option(LILIVY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
set(LILIVY_SANITIZERS "" CACHE STRING
    "Semicolon-separated sanitizers to enable (address;undefined;thread)")

# Valgrind settings used by `ctest -T memcheck`. Any error or definite leak
# makes the test process exit non-zero, so the test fails.
find_program(MEMORYCHECK_COMMAND valgrind)
set(MEMORYCHECK_COMMAND_OPTIONS
    "--leak-check=full --show-leak-kinds=definite,indirect --errors-for-leak-kinds=definite,indirect --track-origins=yes --error-exitcode=1")

include(CTest)

# Before any add_subdirectory: sanitizers apply to every target, third-party
# ones included (see cmake/Sanitizers.cmake for why).
lilivy_apply_sanitizers()

add_subdirectory(src)

if(LILIVY_BUILD_TESTS AND BUILD_TESTING)
    add_subdirectory(tests)
endif()
