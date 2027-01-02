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

# lilivy_add_sharded_test(<executable> <shards> <cost>)
#
# Adds a GoogleTest executable as <shards> CTest tests, <executable>.<i>,
# each running the whole executable with GoogleTest's sharding protocol
# (GTEST_TOTAL_SHARDS, GTEST_SHARD_INDEX), which runs every test case in
# exactly one shard. Under Valgrind a process runs on one core: as one
# process the geometry tests took 2,826 s on CI's runner, the longest test
# of the memcheck run, while as shards `ctest -j` runs them side by side
# (ADR023). `ctest -R <executable>` still selects every shard.
#
# A shard index out of range makes GoogleTest exit with a failure. A shard
# that runs no test case, which more shards than cases would give, passes
# in GoogleTest; the FAIL_REGULAR_EXPRESSION fails it, so a shard count
# can never quietly drop the cases it was meant to run. (A shard whose
# every case failed prints the same line and fails on its exit code as
# well; its output shows the failures.)
#
# MMGT_OPT=0 matters only to a build that selects OCCT's FLEXIBLE memory
# manager, whose pooling would hide the kernel's memory from Valgrind: set
# on every shard, as a guard, so every run of the tests gets it, a local
# memcheck included (OCCT from vcpkg uses calloc and free, which Valgrind
# sees).
#
# An hour each, as the ui suites have (below): a shard that hangs still
# fails, well inside the CI job's limit. COST places the shards in the ui
# suites' order (below), whose costs count down from the number of suites.
function(lilivy_add_sharded_test executable shards cost)
    math(EXPR last "${shards} - 1")
    foreach(index RANGE ${last})
        set(test ${executable}.${index})
        add_test(NAME ${test} COMMAND ${executable})
        set_tests_properties(${test} PROPERTIES
            ENVIRONMENT "GTEST_TOTAL_SHARDS=${shards};GTEST_SHARD_INDEX=${index};MMGT_OPT=0"
            FAIL_REGULAR_EXPRESSION "\\[  PASSED  \\] 0 tests"
            COST ${cost}
            TIMEOUT 3600)
    endforeach()
endfunction()

add_executable(lilivy_core_tests
    core/alloy_test.cpp
    core/camera_test.cpp
    core/colour_test.cpp
    core/command_line_test.cpp
    core/cutter_test.cpp
    core/facets_test.cpp
    core/frame_test.cpp
    core/gem_material_test.cpp
    core/gem_test.cpp
    core/gumball_test.cpp
    core/halo_test.cpp
    core/layer_test.cpp
    core/mesh_test.cpp
    core/message_test.cpp
    core/name_test.cpp
    core/pave_test.cpp
    core/pick_test.cpp
    core/ring_profile_test.cpp
    core/ring_size_test.cpp
    core/setting_test.cpp
    core/snap_test.cpp
    core/spacing_test.cpp
    core/transform_test.cpp
    core/undo_stack_test.cpp
    core/wireframe_test.cpp)

target_link_libraries(lilivy_core_tests PRIVATE lilivy::core GTest::gtest_main)
lilivy_set_warnings(lilivy_core_tests)

# As one process under Valgrind it took 1,297 s on CI's runner (run
# 49346188977), most of it the fancy cuts' sweeps over every corner of the
# proportion ranges. Four shards rather than three part the two longest
# cases, which took one shard to 729 s.
lilivy_add_sharded_test(lilivy_core_tests 4 22)

add_executable(lilivy_render_tests
    render/optics_test.cpp
    render/progress_test.cpp
    render/scene_files_test.cpp
    render/scene_test.cpp
    render/studio_test.cpp)

# The tests reach into the layer's internal headers: the text of scene.json,
# the lights, and the write with a probe. They read the text back with
# nlohmann-json, which the layer itself does without.
target_include_directories(lilivy_render_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/render/src)
target_link_libraries(lilivy_render_tests PRIVATE
    lilivy::render nlohmann_json::nlohmann_json GTest::gtest_main)
lilivy_set_warnings(lilivy_render_tests)
# Paths of this checkout go to the files that read them and to no other, here
# and below: ccache (cmake/CompilerCache.cmake) finds a file another checkout
# compiled only if nothing on its command line names the checkout.
set_source_files_properties(render/scene_files_test.cpp PROPERTIES COMPILE_DEFINITIONS
    LILIVY_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")
# nlohmann-json's C4702 on MSVC, as in src/geometry/CMakeLists.txt.
if(MSVC)
    set_source_files_properties(render/scene_files_test.cpp PROPERTIES COMPILE_OPTIONS /wd4702)
endif()

# One process: its tests are arithmetic and a few small files, with no
# kernel, display or Blender.
lilivy_add_sharded_test(lilivy_render_tests 1 1)

add_executable(lilivy_geometry_tests
    geometry/boolean_test.cpp
    geometry/box_test.cpp
    geometry/curves_test.cpp
    geometry/cutter_test.cpp
    geometry/display_test.cpp
    geometry/document_test.cpp
    geometry/expansion_test.cpp
    geometry/file_errors_test.cpp
    geometry/fillet_test.cpp
    geometry/gem_object_test.cpp
    geometry/gem_test.cpp
    geometry/guarded_test.cpp
    geometry/interchange_test.cpp
    geometry/interrupt_test.cpp
    geometry/isolated_test.cpp
    geometry/mesh_import_test.cpp
    geometry/mesh_winding_test.cpp
    geometry/native_test.cpp
    geometry/primitives_test.cpp
    geometry/print_test.cpp
    geometry/render_mesh_test.cpp
    geometry/replace_file_test.cpp
    geometry/rhino_archive_test.cpp
    geometry/rhino_test.cpp
    geometry/rhino_writer_test.cpp
    fuzz/rhino_fixtures.cpp
    geometry/ring_test.cpp
    geometry/setting_test.cpp
    geometry/slices_test.cpp
    geometry/surface_test.cpp
    geometry/sweep_test.cpp
    geometry/tessellate_test.cpp
    geometry/thin_metal_test.cpp
    geometry/transform_test.cpp)

# The tests reach into the layer's internal headers, and through them into
# OCCT: to throw a kernel exception through the boundary, to move a shape,
# to build a shape the layer has no factory for yet (a lone edge), to write
# a STEP file as other systems write it (XCAF, a style on a sub-shape),
# to write a native file's shape table as no writer of ours would (BinTools),
# to run a boolean with an interrupt's progress and see the kernel's break,
# to walk a copy's surfaces and curves (TKG2d, for those on a face),
# and, through openNURBS, to write and read a .3dm archive, the Rhino
# fixtures among them (fuzz/rhino_fixtures.hpp), taken as bytes.
target_include_directories(lilivy_geometry_tests PRIVATE
    ${PROJECT_SOURCE_DIR}/src/geometry/src ${CMAKE_CURRENT_SOURCE_DIR}/fuzz)
target_include_directories(lilivy_geometry_tests SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(lilivy_geometry_tests PRIVATE
    lilivy::geometry unofficial::opennurbs::opennurbs
    TKDESTEP TKXCAF TKLCAF TKBO TKPrim TKTopAlgo TKBRep TKGeomBase TKG3d TKG2d TKMath TKernel GTest::gtest_main)
lilivy_set_warnings(lilivy_geometry_tests)
# The golden files every format version reads forever (ADR021).
set_source_files_properties(geometry/native_test.cpp PROPERTIES COMPILE_DEFINITIONS
    LILIVY_TEST_DATA_DIR="${PROJECT_SOURCE_DIR}/tests/data")

# As one process under Valgrind it took 2,826 s on CI's runner (run
# 49346188977), the longest test of the memcheck run, and as six shards up
# to 1,201 s: with the ui suites split too, the longest again. Its longest
# case alone (MakeHead's pear) is most of what a shard now takes, so more
# than twelve buy little. They start first: their cost is above the number of
# ui suites, the highest cost of one (below).
lilivy_add_sharded_test(lilivy_geometry_tests 12 25)

# The native reader's fuzz target (ADR021), with Clang and AddressSanitizer
# only: libFuzzer comes with Clang, and MSVC's has no place in the gates.
# Its test runs the seed corpus, each file once, with no mutation
# (fuzz/native_reader_fuzz.cpp says why and how to fuzz by hand).
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC AND "address" IN_LIST LILIVY_SANITIZERS)
    add_executable(lilivy_native_reader_fuzz fuzz/native_reader_fuzz.cpp)
    target_compile_options(lilivy_native_reader_fuzz PRIVATE -fsanitize=fuzzer)
    target_link_options(lilivy_native_reader_fuzz PRIVATE -fsanitize=fuzzer)
    target_include_directories(lilivy_native_reader_fuzz PRIVATE
        ${PROJECT_SOURCE_DIR}/src/geometry/src)
    target_link_libraries(lilivy_native_reader_fuzz PRIVATE lilivy::geometry)
    lilivy_set_warnings(lilivy_native_reader_fuzz)
    file(GLOB lilivy_native_corpus CONFIGURE_DEPENDS
        ${PROJECT_SOURCE_DIR}/tests/data/native/*.lilivy)
    # An empty corpus would leave libFuzzer no file to replay, and it would
    # fuzz until the test times out.
    if(NOT lilivy_native_corpus)
        message(FATAL_ERROR "The fuzz corpus tests/data/native/*.lilivy is empty")
    endif()
    add_test(NAME lilivy_native_reader_fuzz
        COMMAND lilivy_native_reader_fuzz ${lilivy_native_corpus})
    set_tests_properties(lilivy_native_reader_fuzz PROPERTIES ENVIRONMENT "MMGT_OPT=0")
endif()

# The Rhino fixtures as .3dm files, written by openNURBS when the tests run
# (no .3dm is committed, ADR026): the setup of every test that reads them
# as files, on every compiler. It links openNURBS alone.
add_executable(lilivy_rhino_corpus fuzz/rhino_corpus.cpp fuzz/rhino_fixtures.cpp)
target_include_directories(lilivy_rhino_corpus PRIVATE ${PROJECT_SOURCE_DIR}/src/geometry/src)
target_link_libraries(lilivy_rhino_corpus PRIVATE unofficial::opennurbs::opennurbs)
lilivy_set_warnings(lilivy_rhino_corpus)
set(lilivy_rhino_corpus_dir ${CMAKE_CURRENT_BINARY_DIR}/rhino_corpus)
add_test(NAME lilivy_rhino_corpus COMMAND lilivy_rhino_corpus ${lilivy_rhino_corpus_dir})
set_tests_properties(lilivy_rhino_corpus PROPERTIES FIXTURES_SETUP rhino_corpus)

# The Rhino reader's fuzz target (ADR026), as the native reader's: Clang
# and AddressSanitizer only. Its test runs the fixtures' corpus once, with
# no mutation (-runs=0; fuzz/rhino_reader_fuzz.cpp says how to fuzz by
# hand).
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC AND "address" IN_LIST LILIVY_SANITIZERS)
    add_executable(lilivy_rhino_reader_fuzz fuzz/rhino_reader_fuzz.cpp)
    target_compile_options(lilivy_rhino_reader_fuzz PRIVATE -fsanitize=fuzzer)
    target_link_options(lilivy_rhino_reader_fuzz PRIVATE -fsanitize=fuzzer)
    target_include_directories(lilivy_rhino_reader_fuzz PRIVATE
        ${PROJECT_SOURCE_DIR}/src/geometry/src)
    target_link_libraries(lilivy_rhino_reader_fuzz PRIVATE lilivy::geometry)
    lilivy_set_warnings(lilivy_rhino_reader_fuzz)
    add_test(NAME lilivy_rhino_reader_fuzz
        COMMAND lilivy_rhino_reader_fuzz -runs=0 ${lilivy_rhino_corpus_dir})
    set_tests_properties(lilivy_rhino_reader_fuzz PROPERTIES
        ENVIRONMENT "MMGT_OPT=0" FIXTURES_REQUIRED rhino_corpus)
endif()

# The stand-in for Blender the ui tests run (ui/fake_blender.cpp).
add_executable(lilivy_fake_blender ui/fake_blender.cpp)
target_link_libraries(lilivy_fake_blender PRIVATE Qt6::Gui)
lilivy_set_warnings(lilivy_fake_blender)

# QtTest rather than GoogleTest: it drives the event loop and the widgets.
# One executable for every suite: Qt and OpenCASCADE are linked statically,
# so each ui test executable is a link of several GB of memory and close to
# a GB of disk, too much to repeat per suite.
#
# The suites, one per ui/<suite>_test.cpp, from the longest under Valgrind to
# the shortest. This list is the one source of both the executable's test
# files and its CTest tests (below): a suite in ui/main.cpp's table but not
# here is not compiled, and its entry does not link; one here but not in the
# table fails its test.
#
# `<suite>:<shards>` runs the suite as that many CTest tests,
# lilivy_ui_tests.<suite>.<i>, each a share of its test functions
# (`--shard`, ui/main.cpp).
set(lilivy_ui_suites
    main_window:3
    settings:3
    tool_panel:3
    language
    language_fit:3
    settings_end_to_end
    command_panel:3
    gumball
    ribbon
    selection
    render_panel
    geometry_jobs
    viewport
    render_studio
    layers_panel
    properties_panel
    window_frame
    render_run
    view_area
    theme
    render_order
    recent_commands_panel
    icons
    make_child)
list(TRANSFORM lilivy_ui_suites REPLACE "^([a-z_]+)(:[0-9]+)?$" "ui/\\1_test.cpp"
    OUTPUT_VARIABLE lilivy_ui_sources)
add_executable(lilivy_ui_tests ui/main.cpp ${lilivy_ui_sources})
# Each test process starts its own X server on Linux (ui/own_display.hpp).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(lilivy_ui_tests PRIVATE ui/own_display_xvfb.cpp)
else()
    target_sources(lilivy_ui_tests PRIVATE ui/own_display_none.cpp)
endif()
set_target_properties(lilivy_ui_tests PROPERTIES AUTOMOC ON)
target_link_libraries(lilivy_ui_tests PRIVATE lilivy::ui Qt6::Test)
target_include_directories(lilivy_ui_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/ui/src)
lilivy_set_warnings(lilivy_ui_tests)
# The golden document files, which File > Open reads too (ADR021), and the
# Rhino fixtures File > Import reads, which these two suites need written
# first (`rhino_corpus`, below).
set_source_files_properties(ui/main_window_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "LILIVY_TEST_DATA_DIR=\"${PROJECT_SOURCE_DIR}/tests/data\";LILIVY_RHINO_CORPUS_DIR=\"${lilivy_rhino_corpus_dir}\"")
set_source_files_properties(ui/language_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "LILIVY_RHINO_CORPUS_DIR=\"${lilivy_rhino_corpus_dir}\";LILIVY_FAKE_BLENDER_PATH=\"$<TARGET_FILE:lilivy_fake_blender>\"")
# The icon in lilivy.exe, which must be what the brand's SVGs render to.
set_source_files_properties(ui/icons_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "LILIVY_APP_ICON_PATH=\"${PROJECT_SOURCE_DIR}/src/app/lilivy.ico\"")
set_source_files_properties(ui/render_panel_test.cpp ui/render_run_test.cpp
    ui/render_studio_test.cpp PROPERTIES COMPILE_DEFINITIONS
    "LILIVY_FAKE_BLENDER_PATH=\"$<TARGET_FILE:lilivy_fake_blender>\"")
add_dependencies(lilivy_ui_tests lilivy_fake_blender)
# The same qt.conf as the application (cmake/QtRuntime.cmake), so the msvc
# job's run of these tests is also the check that the program finds its
# plugins.
lilivy_qt_runtime(lilivy_ui_tests)

# One CTest test per suite, or per shard of it, each running the executable
# with `--suite` and `--shard` (ui/main.cpp). Under Valgrind a process runs on
# one core, and a main window costs tens of seconds in it, the largest
# part of it styling widgets: in one process the suites ran one after the
# other, while apart `ctest -j` runs them side by side.
# Each test's COST follows its suite's place in the list, longest first:
# CTest starts the costliest tests first, so the longest never starts last.
# An explicit COST also overrides the timings CTest records
# (CTestCostData.txt), so this is the order on every run.
list(LENGTH lilivy_ui_suites cost)
set(lilivy_ui_cases)
foreach(entry IN LISTS lilivy_ui_suites)
    # The indices and the count each test is given come from the one number,
    # so no shard can be missing; main refuses one that no function falls to.
    if(entry MATCHES "^([a-z_]+):([1-9][0-9]*)$")
        set(suite ${CMAKE_MATCH_1})
        set(shards ${CMAKE_MATCH_2})
        math(EXPR last "${shards} - 1")
        foreach(index RANGE ${last})
            set(test lilivy_ui_tests.${suite}.${index})
            add_test(NAME ${test}
                COMMAND lilivy_ui_tests --suite ${suite} --shard ${index}/${shards})
            set_tests_properties(${test} PROPERTIES COST ${cost})
            list(APPEND lilivy_ui_cases ${test})
        endforeach()
    else()
        set(suite ${entry})
        set(test lilivy_ui_tests.${suite})
        add_test(NAME ${test} COMMAND lilivy_ui_tests --suite ${suite})
        set_tests_properties(${test} PROPERTIES COST ${cost})
        list(APPEND lilivy_ui_cases ${test})
    endif()
    math(EXPR cost "${cost} - 1")
endforeach()
# One test function again, in a process where Qt draws every window through
# OpenGL from the start and so keeps the native window it makes first (#218).
# Qt reads that once in a process, so the suite itself cannot ask for it.
if(WIN32)
    set(lilivy_kept_window lilivy_ui_tests.window_frame.kept)
    add_test(NAME ${lilivy_kept_window} COMMAND lilivy_ui_tests --suite window_frame
        the_main_window_opens_at_the_size_asked_for)
    list(APPEND lilivy_ui_cases ${lilivy_kept_window})
endif()
foreach(test IN LISTS lilivy_ui_cases)
    # Under Valgrind Command Panel, then one process and the longest suite,
    # took 1185 s on CI's runner with --track-origins=yes, which a
    # reproduction adds back (VALGRIND_OPTS), close enough to CTest's default
    # of 1500 s to fail on a slow day. An hour, well inside the CI job's
    # limit; a test that hangs still fails.
    set_tests_properties(${test} PROPERTIES TIMEOUT 3600)
    # QtTest gives each test function 300 s of its own and then aborts it;
    # under Valgrind the track's end-to-end test (MainWindowTest::
    # track_end_to_end: a shank, gems, cutters, a boolean, undo, a file and
    # a print) runs past that. The same hour as the suite's, so CTest's
    # timeout, not QtTest's, is the one that catches a hang.
    set(function_timeout "QTEST_FUNCTION_TIMEOUT=3600000")
    # On Linux the test needs an X display, and starts an Xvfb server of its
    # own (LILIVY_UI_TESTS_OWN_DISPLAY, ui/own_display.hpp), so ctest needs
    # no xvfb-run, and suites run side by side never share a display, whose
    # input focus and pointer they would take from each other. The X11
    # platform is named, so that a Wayland session (WSLg sets
    # WAYLAND_DISPLAY) does not send Qt looking for a plugin it lacks.
    # On Windows, the platform plugin is found through qt.conf (above). Qt
    # also searches QT_PLUGIN_PATH, so a value left by another Qt install
    # could load a foreign qwindows.dll: the test runs without it.
    if(WIN32)
        set_tests_properties(${test} PROPERTIES ENVIRONMENT "${function_timeout}"
            ENVIRONMENT_MODIFICATION "QT_PLUGIN_PATH=unset:")
    else()
        set_tests_properties(${test} PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=xcb;LILIVY_UI_TESTS_OWN_DISPLAY=1;${function_timeout}")
        # libxkbcommon-x11 copies X atom names with strndup(name, length)
        # out of replies that are not NUL-terminated, which is valid; ASan's
        # strict_string_checks (the asan preset's ASAN_OPTIONS) wants the
        # NUL and reports it as an overflow. Appended for the ui tests alone,
        # so it wins over the preset's value: every other test keeps the
        # strict check.
        set_tests_properties(${test} PROPERTIES ENVIRONMENT_MODIFICATION
            "ASAN_OPTIONS=string_append::strict_string_checks=0")
    endif()
    # Elsewhere than on Linux there is no display of the test's own: every
    # process shares the desktop and its focus, so the suites hold a lock
    # and run one at a time.
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set_tests_properties(${test} PROPERTIES RESOURCE_LOCK desktop)
    endif()
    # File > Import's tests read the Rhino fixtures as files.
    if(test MATCHES "^lilivy_ui_tests\\.(main_window|language)")
        set_tests_properties(${test} PROPERTIES FIXTURES_REQUIRED rhino_corpus)
    endif()
endforeach()
if(WIN32)
    set_property(TEST ${lilivy_kept_window} APPEND PROPERTY ENVIRONMENT
        "QT_WIDGETS_RHI=1" "QT_WIDGETS_RHI_BACKEND=opengl")
endif()
