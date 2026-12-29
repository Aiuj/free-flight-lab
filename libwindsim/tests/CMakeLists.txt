# Core unit tests
add_executable(windsim_test_core test_core.cpp)
target_link_libraries(windsim_test_core PRIVATE windsim::core)
if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_test_core PRIVATE windsim_compiler_flags)
endif()
add_test(NAME windsim.core COMMAND windsim_test_core)

# World unit tests
add_executable(windsim_test_world test_world.cpp)
target_link_libraries(windsim_test_world PRIVATE windsim::world)
if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_test_world PRIVATE windsim_compiler_flags)
endif()
add_test(NAME windsim.world COMMAND windsim_test_world)

# Site thermals, difficulty settings and the directional wind library (P3T-C, P3-A1)
add_executable(windsim_test_thermals test_thermals.cpp)
target_link_libraries(windsim_test_thermals PRIVATE windsim::world)
if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_test_thermals PRIVATE windsim_compiler_flags)
endif()
add_test(NAME windsim.thermals COMMAND windsim_test_thermals)

# Lake breeze and slope winds (P4-B1)
add_executable(windsim_test_breeze test_breeze.cpp)
target_link_libraries(windsim_test_breeze PRIVATE windsim::world)
target_compile_definitions(windsim_test_breeze PRIVATE WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_test_breeze PRIVATE windsim_compiler_flags)
endif()
add_test(NAME windsim.breeze COMMAND windsim_test_breeze)

# Pure C API test (compiled as C, exercises windsim.h without any C++ types)
if(WINDSIM_WITH_PARAGLIDING OR WINDSIM_WITH_TEST_SPORTS)
    add_executable(windsim_test_capi_c test_capi_c.c)
    target_link_libraries(windsim_test_capi_c PRIVATE windsim::capi)
    if(WINDSIM_WITH_PARAGLIDING)
        target_compile_definitions(windsim_test_capi_c PRIVATE WINDSIM_CAPI_TEST_SPORT="paragliding")
    else()
        target_compile_definitions(windsim_test_capi_c PRIVATE WINDSIM_CAPI_TEST_SPORT="test.drift_point")
    endif()
    add_test(NAME windsim.capi.c COMMAND windsim_test_capi_c)

    # P1 C API integration & regression test (ridge vs uniform, reset, debug-flag invariance, drift_point)
    add_executable(windsim_test_p1_capi test_p1_capi.cpp)
    target_link_libraries(windsim_test_p1_capi PRIVATE windsim::capi)
    target_compile_definitions(windsim_test_p1_capi PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    if(WINDSIM_WITH_PARAGLIDING)
        target_compile_definitions(windsim_test_p1_capi PRIVATE WINDSIM_WITH_PARAGLIDING=1)
    endif()
    if(WINDSIM_WITH_TEST_SPORTS)
        target_compile_definitions(windsim_test_p1_capi PRIVATE WINDSIM_WITH_TEST_SPORTS=1)
    endif()
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_p1_capi PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.p1.capi COMMAND windsim_test_p1_capi)
endif()

# Architecture test with test.drift_point (P0-B9, §6.1)
if(WINDSIM_WITH_TEST_SPORTS)
    add_executable(windsim_test_architecture test_architecture.cpp)
    target_link_libraries(windsim_test_architecture PRIVATE
        windsim::core
        windsim::world
        windsim::sport_drift_point
    )
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_architecture PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.architecture.drift_point COMMAND windsim_test_architecture)
endif()

# Paragliding 6-DOF test suite (P0-D6, §6.2)
if(WINDSIM_WITH_PARAGLIDING)
    add_executable(windsim_test_paragliding test_paragliding.cpp)
    target_compile_definitions(windsim_test_paragliding PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_paragliding PRIVATE
        windsim::core
        windsim::world
        windsim::sport_paragliding
    )
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_paragliding PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.paragliding.6dof COMMAND windsim_test_paragliding)

    # Handling, collapses and spirals of the EN-A, EN-B and EN-C side by side (P4-A21)
    add_executable(windsim_test_wing_classes test_wing_classes.cpp)
    target_compile_definitions(windsim_test_wing_classes PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_wing_classes PRIVATE windsim::sport_paragliding)
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_wing_classes PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.paragliding.wing_classes COMMAND windsim_test_wing_classes)

    # Routes and their tracking, alone and through the C API (P3T-D)
    add_executable(windsim_test_routes test_routes.cpp)
    target_link_libraries(windsim_test_routes PRIVATE windsim::sport_paragliding)
    add_test(NAME windsim.paragliding.routes COMMAND windsim_test_routes)
    add_executable(windsim_test_p3t_capi test_p3t_capi.cpp)
    target_compile_definitions(windsim_test_p3t_capi PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_p3t_capi PRIVATE windsim::capi)
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_routes PRIVATE windsim_compiler_flags)
        target_link_libraries(windsim_test_p3t_capi PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.p3t.capi COMMAND windsim_test_p3t_capi)
    # The breeze through the C API, and the P4 scenarios of Annecy when it is built here (P4-B1)
    add_executable(windsim_test_p4_capi test_p4_capi.cpp)
    target_compile_definitions(windsim_test_p4_capi PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_p4_capi PRIVATE windsim::capi)
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_p4_capi PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.p4.capi COMMAND windsim_test_p4_capi)
    # The P3 scenario presets of the real site. Skipped without its local package.
    add_executable(windsim_test_p3_scenarios test_p3_scenarios.cpp)
    target_compile_definitions(windsim_test_p3_scenarios PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_p3_scenarios PRIVATE windsim::capi)
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_p3_scenarios PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.p3.scenarios COMMAND windsim_test_p3_scenarios)
    set_tests_properties(windsim.p3.scenarios PROPERTIES SKIP_RETURN_CODE 77)

    # An autopilot finishes each route of the real site. Skipped without its local package.
    add_executable(windsim_test_route_flights test_route_flights.cpp)
    target_compile_definitions(windsim_test_route_flights PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_route_flights PRIVATE windsim::capi)
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_route_flights PRIVATE windsim_compiler_flags)
    endif()
    add_test(NAME windsim.p3t.route_flights COMMAND windsim_test_route_flights)
    set_tests_properties(windsim.p3t.route_flights PROPERTIES SKIP_RETURN_CODE 77)
    # The same around Lake Annecy, with both lake tours.
    add_test(NAME windsim.p4.lake_tour_flights
        COMMAND windsim_test_route_flights annecy-planfait)
    set_tests_properties(windsim.p4.lake_tour_flights PROPERTIES SKIP_RETURN_CODE 77)
    # And over the Verdon, one test per site so that ctest runs them side by side.
    foreach(site moustiers-verdon aiguines-verdon)
        add_test(NAME windsim.p4.route_flights.${site}
            COMMAND windsim_test_route_flights ${site})
        set_tests_properties(windsim.p4.route_flights.${site} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()

    # The air over the relief of every real site (P4-B10). Skipped without a local package.
    add_executable(windsim_test_site_air test_site_air.cpp)
    target_compile_definitions(windsim_test_site_air PRIVATE
        WINDSIM_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(windsim_test_site_air PRIVATE windsim::capi windsim::core)
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_test_site_air PRIVATE windsim_compiler_flags)
    endif()
    foreach(site romaniere-barres-rouges annecy-planfait moustiers-verdon aiguines-verdon)
        add_test(NAME windsim.p4.site_air.${site} COMMAND windsim_test_site_air ${site})
        set_tests_properties(windsim.p4.site_air.${site} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()

    # P0-D7 Integration rate study benchmark (run directly in win-release)
    add_executable(windsim_bench_rate_study bench_rate_study.cpp)
    target_link_libraries(windsim_bench_rate_study PRIVATE
        windsim::core
        windsim::world
        windsim::sport_paragliding
    )
    if(TARGET windsim_compiler_flags)
        target_link_libraries(windsim_bench_rate_study PRIVATE windsim_compiler_flags)
    endif()
endif()
