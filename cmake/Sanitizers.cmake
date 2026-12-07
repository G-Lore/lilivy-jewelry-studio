# Runtime sanitizers, driven by the LILIVY_SANITIZERS cache variable.
# Example: cmake --preset asan  (sets LILIVY_SANITIZERS=address;undefined)
#
# Applied to EVERY target built in this tree, third-party ones included
# (GoogleTest). Instrumenting only our own targets breaks the build in two
# ways: MSVC refuses to link objects that disagree on ASan's container
# annotations (LNK2038 'annotate_string'), and libstdc++/libc++
# container-overflow checks report false positives when a container crosses
# from instrumented into uninstrumented code.
#
# Libraries from vcpkg (OpenCASCADE, ADR011) are built outside this tree and
# are not instrumented. ASan still checks the heap they share with us, through
# its allocator interceptors, but not their own stack or globals. On Windows
# they are DLLs, so the LNK2038 check above, which compares the objects linked
# into one image, never sees them.
#
# Sanitizers and Valgrind must not be combined: use the `debug` preset for
# Valgrind and the `asan` preset for AddressSanitizer + UBSan.

function(lilivy_apply_sanitizers)
    if(NOT LILIVY_SANITIZERS)
        return()
    endif()

    if(MSVC)
        foreach(sanitizer IN LISTS LILIVY_SANITIZERS)
            if(NOT sanitizer STREQUAL "address")
                message(FATAL_ERROR
                    "MSVC supports only the 'address' sanitizer; '${sanitizer}' "
                    "was requested. Use the asan preset on Linux for the others.")
            endif()
        endforeach()
        add_compile_options(/fsanitize=address)
        # MSVC rejects /RTC1 (in CMake's default Debug flags) together with
        # /fsanitize=address (error D8016), and ASan ignores incremental
        # linking with a warning (LNK4300).
        string(REGEX REPLACE "/RTC[1csu]+" "" flags "${CMAKE_CXX_FLAGS_DEBUG}")
        set(CMAKE_CXX_FLAGS_DEBUG "${flags}" PARENT_SCOPE)
        add_link_options(/INCREMENTAL:NO)
        return()
    endif()

    list(JOIN LILIVY_SANITIZERS "," sanitizer_list)
    # Every check aborts at its first report, except alignment: UBSan reads
    # its suppressions file (tests/ubsan.supp, ADR015) only for a check that
    # can recover. The asan test preset sets halt_on_error=1, so an alignment
    # report the file does not suppress still ends the test.
    add_compile_options(
        -fsanitize=${sanitizer_list}
        -fno-sanitize-recover=all
        -fsanitize-recover=alignment
        -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${sanitizer_list})
endfunction()
