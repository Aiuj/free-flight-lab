cmake_minimum_required(VERSION 3.28)

project(free-flight-lab
    VERSION 0.1.0
    DESCRIPTION "Deterministic C++20 wind sports simulation library and headless CLI"
    LANGUAGES C CXX
)

# Enforce C++20 and C99/C11 without compiler extensions
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# This project uses headers, not C++20 modules. Avoid Ninja's module dyndep
# scanning; normal compiler-generated header dependencies remain enabled.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Export compile_commands.json for tooling
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Project build options
option(WINDSIM_WITH_PARAGLIDING "Build the paragliding sport module" ON)
option(WINDSIM_WITH_TEST_SPORTS "Build test-only sport fixtures (never enable in production builds)" OFF)
option(BUILD_TESTING "Build and register CTest unit and architecture tests" ON)

# Strict compiler and floating-point flags (defines windsim_compiler_flags INTERFACE target)
include(cmake/CompilerFlags.cmake)

# Dependency rule verification target (AGENTS.md §3)
add_custom_target(windsim_check_dependency_rule
    COMMAND ${CMAKE_COMMAND}
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckDependencyRule.cmake"
    COMMENT "Checking Free Flight Lab module dependency rules"
    VERBATIM
)

if(BUILD_TESTING)
    include(CTest)
    enable_testing()

    add_test(
        NAME windsim.architecture.dependency_rule
        COMMAND ${CMAKE_COMMAND}
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckDependencyRule.cmake"
    )
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libwindsim/CMakeLists.txt")
    add_subdirectory(libwindsim)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/windsim-cli/CMakeLists.txt")
    add_subdirectory(apps/windsim-cli)
endif()
