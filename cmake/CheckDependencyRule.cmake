# CheckDependencyRule.cmake
# Enforces AGENTS.md §3 / Design §3.2 dependency boundaries:
#   1. libwindsim/core/ and libwindsim/world/ MUST NOT include sports/, Unreal, or Python headers.
#   2. Sport modules MUST NOT include each other (paragliding <-> testing/drift_point).
#   3. unreal/WindSimUE/Source/ MUST NOT include libwindsim/core/, world/, or sports/ directly
#      (Unreal communicates with libwindsim exclusively through windsim.h).
#
# Usage:
#   cmake -DSOURCE_DIR=<repo_root> -P cmake/CheckDependencyRule.cmake

if(NOT DEFINED SOURCE_DIR)
    get_filename_component(SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
endif()

set(_violations "")

function(_check_files_for_forbidden_includes dir_rel patterns rule_desc)
    set(_abs_dir "${SOURCE_DIR}/${dir_rel}")
    if(NOT EXISTS "${_abs_dir}")
        return()
    endif()

    file(GLOB_RECURSE _files
        "${_abs_dir}/*.h"
        "${_abs_dir}/*.hpp"
        "${_abs_dir}/*.c"
        "${_abs_dir}/*.cpp"
    )

    foreach(_file IN LISTS _files)
        file(RELATIVE_PATH _rel "${SOURCE_DIR}" "${_file}")
        file(STRINGS "${_file}" _lines)
        set(_line_num 0)
        foreach(_line IN LISTS _lines)
            math(EXPR _line_num "${_line_num} + 1")
            if(_line MATCHES "^[ \t]*#[ \t]*include[ \t]*[\"<]([^\">]+)[\">]")
                set(_inc "${CMAKE_MATCH_1}")
                foreach(_pat IN LISTS patterns)
                    if(_inc MATCHES "${_pat}")
                        list(APPEND _violations "${_rel}:${_line_num}: forbidden include '${_inc}' (${rule_desc})")
                        break()
                    endif()
                endforeach()
            endif()
        endforeach()
    endforeach()

    set(_violations "${_violations}" PARENT_SCOPE)
endfunction()

# Rule 1: core/ and world/ must never include sports, Unreal, or Python headers
set(_core_world_forbidden
    "(^|/)sports/"
    "paragliding"
    "drift_point"
    "(^|/)Python\\.h$"
    "(^|/)pybind11/"
    "(^|/)CoreMinimal\\.h$"
    "(^|/)Engine/"
    "(^|/)UObject/"
    "(^|/)Unreal"
    "(^|/)Modules/ModuleManager\\.h$"
)

_check_files_for_forbidden_includes("libwindsim/core" "${_core_world_forbidden}" "core cannot depend on sports/Unreal/Python")
_check_files_for_forbidden_includes("libwindsim/world" "${_core_world_forbidden}" "world cannot depend on sports/Unreal/Python")

# Rule 2: sports must never depend on each other
_check_files_for_forbidden_includes("libwindsim/sports/paragliding" "(^|/)testing/;drift_point" "paragliding cannot depend on test sports")
_check_files_for_forbidden_includes("libwindsim/sports/testing/drift_point" "(^|/)paragliding" "drift_point cannot depend on paragliding")

# Rule 3: Unreal host must only talk to libwindsim through windsim.h
_check_files_for_forbidden_includes(
    "unreal/WindSimUE/Source"
    "(^|/)libwindsim/(core|world|sports)/;(^|/)windsim/(core|world|sports)/"
    "Unreal must include windsim.h only"
)

if(_violations)
    message(STATUS "Dependency rule check FAILED:")
    foreach(_v IN LISTS _violations)
        message(STATUS "  [VIOLATION] ${_v}")
    endforeach()
    message(FATAL_ERROR "Dependency rule violated (see AGENTS.md §3 / Design §3.2).")
else()
    message(STATUS "Dependency rule check PASSED.")
endif()
