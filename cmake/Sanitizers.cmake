# Runtime sanitizers, driven by the LILIVY_SANITIZERS cache variable.
# Example: cmake --preset asan  (sets LILIVY_SANITIZERS=address;undefined)
#
# Applied to EVERY target, third-party ones included (GoogleTest today,
# OpenCASCADE later when built from source). Instrumenting only our own
# targets breaks the build in two ways: MSVC refuses to link objects that
# disagree on ASan's container annotations (LNK2038 'annotate_string'), and
# libstdc++/libc++ container-overflow checks report false positives when a
# container crosses from instrumented into uninstrumented code.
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
    add_compile_options(
        -fsanitize=${sanitizer_list}
        -fno-sanitize-recover=all
        -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${sanitizer_list})
endfunction()
