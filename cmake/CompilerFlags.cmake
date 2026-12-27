# CompilerFlags.cmake
# Strict deterministic C++20 / C11 compiler flags for libwindsim (AGENTS.md §5 & §10).
# Applied identically across every preset (win-debug, win-release, win-release-core).

add_library(windsim_compiler_flags INTERFACE)
add_library(windsim::compiler_flags ALIAS windsim_compiler_flags)

target_compile_features(windsim_compiler_flags INTERFACE cxx_std_20)

if(MSVC)
    target_compile_options(windsim_compiler_flags INTERFACE
        # Warnings as errors
        /W4
        /WX
        # UTF-8 source and execution character sets (independent of Windows fr-FR locale)
        /utf-8
        # Strict IEEE-754 floating point; under MSVC, /fp:precise disables FMA
        # contraction by default (no /fp:contract flag exists on MSVC cl.exe).
        # /fp:except- is set explicitly to match across all presets.
        /fp:precise
        /fp:except-
        # Strict C++20 conformance (C++ files only)
        $<$<COMPILE_LANGUAGE:CXX>:/permissive->
        $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>
        $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
    )

    target_compile_definitions(windsim_compiler_flags INTERFACE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _CRT_SECURE_NO_WARNINGS
    )
else()
    # Fallback flags if ever analyzed with Clang/GCC
    target_compile_options(windsim_compiler_flags INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Werror
        -ffp-contract=off
        -fno-fast-math
    )
endif()
