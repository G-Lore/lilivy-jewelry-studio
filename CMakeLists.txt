cmake_minimum_required(VERSION 3.28)

# Before project(), which already writes CMakeCache.txt and CMakeFiles/
# into the binary directory — the source tree, in an in-source build.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not allowed. Use a CMake preset.")
endif()

# Dependencies come from vcpkg in manifest mode (ADR011): the presets point
# CMAKE_TOOLCHAIN_FILE into $VCPKG_ROOT. Also before project(), which loads
# the toolchain: without VCPKG_ROOT the path is "/scripts/buildsystems/...",
# and CMake's own error names that file but not the variable to set.
if(NOT EXISTS "${CMAKE_TOOLCHAIN_FILE}")
    message(FATAL_ERROR
        "The vcpkg toolchain was not found (CMAKE_TOOLCHAIN_FILE is "
        "'${CMAKE_TOOLCHAIN_FILE}'). Set VCPKG_ROOT to a full vcpkg clone, or "
        "on Windows configure from Visual Studio or its Developer PowerShell "
        "with its vcpkg component, and configure through a preset; see "
        "CONTRIBUTING.md, Prerequisites.")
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
include(CompilerCache)
include(CompilerWarnings)
include(Sanitizers)

option(LILIVY_BUILD_TESTS "Build the unit tests" ON)
option(LILIVY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)
set(LILIVY_SANITIZERS "" CACHE STRING
    "Semicolon-separated sanitizers to enable (address;undefined;thread)")

# Valgrind settings used by `ctest -T memcheck`. Any error or definite leak
# makes the test process exit non-zero, so the test fails.
#
# No --track-origins=yes: it doubles the run and finds nothing more; it only
# says where an uninitialised value was created. To reproduce such a report,
# add it through the environment, which Valgrind reads on top of these:
# `VALGRIND_OPTS=--track-origins=yes ctest -T memcheck -R <test>` (ADR020).
find_program(MEMORYCHECK_COMMAND valgrind)
set(MEMORYCHECK_COMMAND_OPTIONS
    "--leak-check=full --show-leak-kinds=definite,indirect --errors-for-leak-kinds=definite,indirect --error-exitcode=1")
# Third-party findings only (Qt's platform libraries: fontconfig, Mesa, X11),
# one commented stanza each. Nothing in our own code is ever suppressed.
set(MEMORYCHECK_SUPPRESSIONS_FILE "${PROJECT_SOURCE_DIR}/tests/valgrind.supp")

include(CTest)

# Before any add_subdirectory: sanitizers apply to every target, third-party
# ones included (see cmake/Sanitizers.cmake for why).
lilivy_apply_sanitizers()

# OpenCASCADE, from vcpkg (ADR011). Found here rather than in src/geometry
# because imported targets are visible only in the directory that finds them
# and below it, and the geometry tests link the kernel too. These modules hold
# every toolkit the geometry layer uses, and everything those depend on: STEP
# and STL (DataExchange) read and write through an XCAF document
# (ApplicationFramework), whose toolkit links OpenCASCADE's own viewer
# (Visualization) although nothing here draws with it (ADR012, ADR016).
find_package(OpenCASCADE CONFIG REQUIRED
    COMPONENTS FoundationClasses ModelingData ModelingAlgorithms Visualization
        ApplicationFramework DataExchange)

# nlohmann-json, for the native document's manifest (ADR021): read through
# its SAX interface, never into a DOM. Header-only; linked PRIVATE by the
# geometry layer, and found here, as the kernel is, so that the targets
# which link that static library see it too.
find_package(nlohmann_json CONFIG REQUIRED)

# openNURBS, for Rhino .3dm files, through the overlay port in ports/opennurbs
# (ADR026): vcpkg has none of its own. A static library that installs no
# CMake package, so the port writes the target. Linked PRIVATE by the
# geometry layer and found here, as the kernel is, for the same reason.
find_package(unofficial-opennurbs CONFIG REQUIRED)

# Manifold, the mesh library that checks and unites an imported mesh's closed
# shells (ADR027): from the baseline, serial (no TBB). Linked PRIVATE by the
# geometry layer and found here, as the kernel is, for the same reason.
find_package(manifold CONFIG REQUIRED)
# Its target hands every user MANIFOLD_PAR=-1, which no header it installs
# reads (3.5.5), and which clang-tidy reports as a command-line macro whose
# replacement is not in parentheses, in every source of the layer. Left out.
get_target_property(lilivy_manifold_definitions manifold::manifold INTERFACE_COMPILE_DEFINITIONS)
list(FILTER lilivy_manifold_definitions EXCLUDE REGEX "^MANIFOLD_PAR=")
set_target_properties(manifold::manifold PROPERTIES
    INTERFACE_COMPILE_DEFINITIONS "${lilivy_manifold_definitions}")

# Qt and KDDockWidgets, from vcpkg too, for the ui layer and its tests. Here
# for the same reason as OpenCASCADE: the tests link them as well. Qt Svg
# renders the icons (ADR017).
find_package(Qt6 CONFIG REQUIRED COMPONENTS Widgets OpenGLWidgets Svg Test)
find_package(KDDockWidgets-qt6 CONFIG REQUIRED)
include(QtRuntime)

add_subdirectory(src)

if(LILIVY_BUILD_TESTS AND BUILD_TESTING)
    add_subdirectory(tests)
endif()
