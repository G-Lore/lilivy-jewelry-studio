# unofficial::opennurbs::opennurbs, the static openNURBS library, written by
# hand because openNURBS installs no CMake package (ADR026). Link it with no
# definitions of your own: neither OPENNURBS_IMPORTS nor OPENNURBS_EXPORTS,
# which are for its DLL.

include(CMakeFindDependencyMacro)
find_dependency(ZLIB)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_dependency(unofficial-libuuid CONFIG)
endif()

if(NOT TARGET unofficial::opennurbs::opennurbs)
    get_filename_component(_opennurbs_prefix "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
    set(_opennurbs_library
        "${CMAKE_STATIC_LIBRARY_PREFIX}opennurbsStatic${CMAKE_STATIC_LIBRARY_SUFFIX}")

    add_library(unofficial::opennurbs::opennurbs STATIC IMPORTED)
    set_target_properties(unofficial::opennurbs::opennurbs PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${_opennurbs_prefix}/include/opennurbs"
        IMPORTED_LINK_INTERFACE_LANGUAGES CXX)

    set_property(TARGET unofficial::opennurbs::opennurbs APPEND PROPERTY
        IMPORTED_CONFIGURATIONS RELEASE)
    set_target_properties(unofficial::opennurbs::opennurbs PROPERTIES
        IMPORTED_LOCATION_RELEASE "${_opennurbs_prefix}/lib/${_opennurbs_library}")
    if(EXISTS "${_opennurbs_prefix}/debug/lib/${_opennurbs_library}")
        set_property(TARGET unofficial::opennurbs::opennurbs APPEND PROPERTY
            IMPORTED_CONFIGURATIONS DEBUG)
        set_target_properties(unofficial::opennurbs::opennurbs PROPERTIES
            IMPORTED_LOCATION_DEBUG "${_opennurbs_prefix}/debug/lib/${_opennurbs_library}")
    endif()

    # What upstream's CMakeLists links the static library with, the vendored
    # libraries replaced by vcpkg's. Rpcrt4 (UuidCreate) is otherwise named
    # only by a #pragma comment in opennurbs_uuid.cpp.
    if(WIN32)
        set_target_properties(unofficial::opennurbs::opennurbs PROPERTIES
            INTERFACE_LINK_LIBRARIES "ZLIB::ZLIB;Shlwapi;Usp10;Rpcrt4")
    else()
        set_target_properties(unofficial::opennurbs::opennurbs PROPERTIES
            INTERFACE_LINK_LIBRARIES "ZLIB::ZLIB;unofficial::UUID::uuid")
    endif()

    unset(_opennurbs_library)
    unset(_opennurbs_prefix)
endif()
