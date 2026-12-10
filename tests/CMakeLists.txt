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
    core/camera_test.cpp
    core/colour_test.cpp
    core/command_line_test.cpp
    core/gumball_test.cpp
    core/layer_test.cpp
    core/mesh_test.cpp
    core/pick_test.cpp
    core/ring_size_test.cpp
    core/snap_test.cpp
    core/transform_test.cpp
    core/undo_stack_test.cpp
    core/wireframe_test.cpp)

target_link_libraries(lilivy_core_tests PRIVATE lilivy::core GTest::gtest_main)
lilivy_set_warnings(lilivy_core_tests)

# One CTest test per executable keeps Valgrind runs cheap (one process).
add_test(NAME lilivy_core_tests COMMAND lilivy_core_tests)

add_executable(lilivy_geometry_tests
    geometry/boolean_test.cpp
    geometry/box_test.cpp
    geometry/curves_test.cpp
    geometry/display_test.cpp
    geometry/document_test.cpp
    geometry/fillet_test.cpp
    geometry/guarded_test.cpp
    geometry/interchange_test.cpp
    geometry/primitives_test.cpp
    geometry/sweep_test.cpp
    geometry/tessellate_test.cpp
    geometry/transform_test.cpp)

# The tests reach into the layer's internal headers, and through them into
# OCCT: to throw a kernel exception through the boundary, to move a shape,
# to build a shape the layer has no factory for yet (a lone edge), and to
# write a STEP file as other systems write it (XCAF, a style on a sub-shape).
target_include_directories(lilivy_geometry_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/geometry/src)
target_include_directories(lilivy_geometry_tests SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(lilivy_geometry_tests PRIVATE
    lilivy::geometry TKDESTEP TKXCAF TKLCAF TKBO TKPrim TKTopAlgo TKBRep TKG3d TKMath TKernel GTest::gtest_main)
lilivy_set_warnings(lilivy_geometry_tests)

add_test(NAME lilivy_geometry_tests COMMAND lilivy_geometry_tests)
# OCCT from vcpkg uses its native allocator (calloc and free), which Valgrind
# sees. MMGT_OPT=0 matters only to a build that selects OCCT's FLEXIBLE memory
# manager, whose pooling would hide the kernel's memory: set here, as a guard
# against that, so every run of the test gets it, a local memcheck included.
set_tests_properties(lilivy_geometry_tests PROPERTIES ENVIRONMENT "MMGT_OPT=0")

# QtTest rather than GoogleTest: it drives the event loop and the widgets.
# One executable, one CTest test, as above (tests/ui/main.cpp runs every suite).
add_executable(lilivy_ui_tests
    ui/command_panel_test.cpp
    ui/gumball_test.cpp
    ui/icons_test.cpp
    ui/layers_panel_test.cpp
    ui/main.cpp
    ui/main_window_test.cpp
    ui/make_child_test.cpp
    ui/properties_panel_test.cpp
    ui/recent_commands_panel_test.cpp
    ui/ribbon_test.cpp
    ui/selection_test.cpp
    ui/theme_test.cpp
    ui/view_area_test.cpp
    ui/viewport_test.cpp)
# Each test process starts its own X server on Linux (ui/own_display.hpp).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(lilivy_ui_tests PRIVATE ui/own_display_xvfb.cpp)
else()
    target_sources(lilivy_ui_tests PRIVATE ui/own_display_none.cpp)
endif()
set_target_properties(lilivy_ui_tests PROPERTIES AUTOMOC ON)
target_link_libraries(lilivy_ui_tests PRIVATE lilivy::ui Qt6::Test)
lilivy_set_warnings(lilivy_ui_tests)
# The same qt.conf as the application (cmake/QtRuntime.cmake), so the msvc
# job's run of this test is also the check that the program finds its plugins.
lilivy_qt_runtime(lilivy_ui_tests)

add_test(NAME lilivy_ui_tests COMMAND lilivy_ui_tests)
# Every suite runs in this one process, and under Valgrind each main window a
# test opens costs tens of seconds, most of it styling widgets and rendering
# icons: past CTest's default of 1500 s once the ribbon came. An hour, well
# inside the CI job's limit; a test that hangs still fails.
set_tests_properties(lilivy_ui_tests PROPERTIES TIMEOUT 3600)
# On Linux the test needs an X display, and starts an Xvfb server of its own
# (LILIVY_UI_TESTS_OWN_DISPLAY, ui/own_display.hpp), so ctest needs no
# xvfb-run, and ui tests run side by side never share a display, whose input
# focus and pointer they would take from each other. The X11 platform is
# named, so that a Wayland session (WSLg sets WAYLAND_DISPLAY) does not send
# Qt looking for a plugin it lacks.
# On Windows, the platform plugin is found through qt.conf (above). Qt also
# searches QT_PLUGIN_PATH, so a value left by another Qt install could load
# a foreign qwindows.dll: the test runs without it.
if(WIN32)
    set_tests_properties(lilivy_ui_tests PROPERTIES ENVIRONMENT_MODIFICATION
        "QT_PLUGIN_PATH=unset:")
else()
    set_tests_properties(lilivy_ui_tests PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=xcb;LILIVY_UI_TESTS_OWN_DISPLAY=1")
    # libxkbcommon-x11 copies X atom names with strndup(name, length) out of
    # replies that are not NUL-terminated, which is valid; ASan's
    # strict_string_checks (the asan preset's ASAN_OPTIONS) wants the NUL and
    # reports it as an overflow. Appended for this test alone, so it wins over
    # the preset's value: every other test keeps the strict check.
    set_tests_properties(lilivy_ui_tests PROPERTIES ENVIRONMENT_MODIFICATION
        "ASAN_OPTIONS=string_append::strict_string_checks=0")
endif()
