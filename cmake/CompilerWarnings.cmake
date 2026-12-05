# Strict warning set applied to every first-party target.
# Third-party code (GoogleTest, OCCT, Qt) is NOT compiled with these flags.

function(lilivy_set_warnings target)
    set(gcc_clang_common
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wsign-conversion
        -Wold-style-cast
        -Wcast-align
        -Wcast-qual
        -Wnon-virtual-dtor
        -Woverloaded-virtual
        -Wnull-dereference
        -Wdouble-promotion
        -Wformat=2
        -Wimplicit-fallthrough
        -Wunused)

    set(gcc_only
        -Wuseless-cast
        -Wduplicated-cond
        -Wduplicated-branches
        -Wlogical-op
        -Wmisleading-indentation)

    set(msvc_flags
        /W4
        /permissive-
        /utf-8
        /w14242 # conversion, possible loss of data
        /w14254 # larger bit field to smaller bit field
        /w14263 # member function does not override base virtual
        /w14265 # class has virtual functions but non-virtual destructor
        /w14287 # unsigned/negative constant mismatch
        /w14296 # expression is always true/false
        /w14311 # pointer truncation
        /w14826 # sign-extended conversion
        /w14905 # wide string literal cast to LPSTR
        /w14906 # string literal cast to LPWSTR
        /w14928) # illegal copy-initialization

    if(LILIVY_WARNINGS_AS_ERRORS)
        list(APPEND gcc_clang_common -Werror)
        list(APPEND msvc_flags /WX)
    endif()

    if(MSVC)
        target_compile_options(${target} PRIVATE ${msvc_flags})
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${target} PRIVATE ${gcc_clang_common} ${gcc_only})
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${target} PRIVATE ${gcc_clang_common})
    endif()
endfunction()
