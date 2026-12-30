# The compiler settings of every target of ours: C++20, warnings as errors, and floating-point maths
# that rounds the same everywhere.
#
# The Layout has to be exact on every system (ADR 0001), so:
# - never merge a multiplication and an addition into one step, which rounds once instead of twice.
#   GCC and Clang do that by default where the processor can, and GCC on GitHub's Linux machines
#   builds for such processors;
# - no fast-math;
# - the compiler's default processor: never -march=native or /arch:AVX2.
# tests/unit/FloatingPointTest.cpp checks the first two. The libraries we link don't get these
# settings: on Linux, cmake/triplets/x64-linux-exact.cmake turns off the merging for them, and
# tests/unit/Geometry/ClipperTest.cpp checks it for Clipper2.
function(city_grammar_compiler_settings target)
    target_compile_features(${target} PUBLIC cxx_std_20)
    set_target_properties(
        ${target} PROPERTIES CXX_EXTENSIONS OFF COMPILE_WARNING_AS_ERROR ON
    )
    if(MSVC)
        target_compile_options(
            ${target}
            PRIVATE
                /MP
                /fp:precise
                /W4
                /permissive-
                /utf-8
                /Zc:__cplusplus
                /Zc:preprocessor
                /w44242
                /w44365
        )
    else()
        target_compile_options(
            ${target}
            PRIVATE
                -ffp-contract=off
                -fno-fast-math
                -Wall
                -Wextra
                -Wpedantic
                -Wconversion
                -Wsign-conversion
                -Wshadow
                -Wcast-qual
                -Wformat=2
                -Wundef
                -Wold-style-cast
                -Wnon-virtual-dtor
                -Woverloaded-virtual
                -Wnull-dereference
                -Wdouble-promotion
                -Wimplicit-fallthrough
                -Wextra-semi
        )
    endif()
endfunction()
