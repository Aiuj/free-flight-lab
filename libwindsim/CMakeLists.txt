add_subdirectory(core)
add_subdirectory(world)

if(WINDSIM_WITH_PARAGLIDING)
    add_subdirectory(sports/paragliding)
endif()

if(WINDSIM_WITH_TEST_SPORTS)
    add_subdirectory(sports/testing/drift_point)
endif()

add_subdirectory(capi)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
