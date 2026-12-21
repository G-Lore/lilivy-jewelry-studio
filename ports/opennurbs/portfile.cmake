# openNURBS through an overlay port: vcpkg has none, at our baseline or
# upstream (ADR026). Static only, and built against vcpkg's zlib and, on
# Linux, libuuid instead of the copies it vendors.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO mcneel/opennurbs
    REF "v${VERSION}"
    SHA512 44dc4ecb8d898abe879bdd2561940a4a56a7dc58fa7dede66f689e55fe8335cc170342dd05a287fd68ed76c2502d7924e501a955d950add2e6c99499889a106a
    HEAD_REF 8.x
    PATCHES
        # Builds opennurbsStatic alone: upstream builds the shared OpenNURBS
        # from the same sources too, which would double the build.
        0001-static-library-only.patch
        # zlib (vendored with Z_PREFIX and MY_ZCALLOC) and libuuid (vendored
        # as android_uuid, whose symbols collide with the libuuid that
        # fontconfig brings into Qt's link) from vcpkg. The vendored FreeType
        # 2.6.3 was built and linked on Linux, yet never used there:
        # OPENNURBS_FREETYPE_SUPPORT is off outside Android.
        0002-zlib-and-libuuid-from-vcpkg.patch
        # In a Debug build on 64-bit Windows, ON_String::IsValid and
        # ON_wString::IsValid take a string stored above 8 TiB for a corrupt
        # one and empty it, and the archive writer checks every string it
        # writes. The user address space there has been 128 TiB since
        # Windows 8.1, and Windows 11 put our heap above 8 TiB, so every name
        # was written empty. The bound becomes 128 TiB.
        0003-debug-string-check-on-64-bit-windows.patch
)

# The vendored copies, removed so that nothing can build against them.
file(REMOVE_RECURSE
    "${SOURCE_PATH}/zlib"
    "${SOURCE_PATH}/android_uuid"
    "${SOURCE_PATH}/freetype263")

# MSVC refuses to link objects that disagree on the STL's ASan container
# annotations (LNK2038 'annotate_string', 'annotate_vector'), and this static
# library is linked into our AddressSanitizer builds as well as plain ones
# (cmake/Sanitizers.cmake). _ANNOTATE_STL compiles the annotation code in,
# active only under an ASan runtime, and leaves out the mismatch check: the
# STL's own answer for a static library linked into both.
if(VCPKG_TARGET_IS_WINDOWS)
    string(APPEND VCPKG_C_FLAGS " /D_ANNOTATE_STL")
    string(APPEND VCPKG_CXX_FLAGS " /D_ANNOTATE_STL")
endif()

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DBUILD_TESTING=OFF)

vcpkg_cmake_install()

# Every top-level header, rather than upstream's install list, which misses
# some that opennurbs.h includes (opennurbs_cpp_base.h, among others).
file(GLOB headers "${SOURCE_PATH}/opennurbs*.h")
file(INSTALL ${headers} DESTINATION "${CURRENT_PACKAGES_DIR}/include/opennurbs")

# openNURBS installs no CMake package: this one is written by hand.
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/unofficial-opennurbs-config.cmake"
    DESTINATION "${CURRENT_PACKAGES_DIR}/share/unofficial-opennurbs")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage"
    DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
