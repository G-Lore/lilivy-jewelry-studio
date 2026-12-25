# ccache in front of the compiler, on Linux, where it is installed. Optional:
# without it, the build is the same and only slower. It pays where the same
# source is compiled again: scripts/check-series.sh, which starts from an
# empty build tree on every run, a preset rebuilt from nothing, a branch
# switched back.
#
# CCACHE_BASEDIR makes the paths under the source tree relative before ccache
# hashes them, so that another checkout of the same source finds what this one
# compiled; CCACHE_ABSSTDERR gives the compiler's messages their full paths
# back. Debug information keeps the build directory, and ccache hashes that
# too, unless CCACHE_NOHASHDIR is set: check-series.sh sets it, for a
# worktree nobody debugs in, and a build of your own never gets an object
# whose debug information points into a worktree since removed.
#
# A launcher chosen by hand (CMAKE_CXX_COMPILER_LAUNCHER, as a cache or an
# environment variable) is left alone; LILIVY_CCACHE=OFF builds without one.

option(LILIVY_CCACHE "Compile through ccache where it is installed (Linux)" ON)

if(LILIVY_CCACHE AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux"
        AND NOT DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
    # Neither the path nor the launcher is cached, so the next configure looks
    # again: a cached path would outlive an uninstalled ccache, and fail every
    # compile.
    find_program(LILIVY_CCACHE_PROGRAM ccache NO_CACHE)
    if(LILIVY_CCACHE_PROGRAM)
        set(CMAKE_CXX_COMPILER_LAUNCHER
            ${CMAKE_COMMAND} -E env
            CCACHE_BASEDIR=${PROJECT_SOURCE_DIR} CCACHE_ABSSTDERR=true
            ${LILIVY_CCACHE_PROGRAM})
        message(STATUS "Compiling through ccache: ${LILIVY_CCACHE_PROGRAM}")
    endif()
endif()
