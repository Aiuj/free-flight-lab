add_executable(windsim-cli
    src/main.cpp
)

target_compile_features(windsim-cli PRIVATE cxx_std_20)
target_link_libraries(windsim-cli PRIVATE
    windsim::capi
    windsim::core
    windsim::world
)

if(WINDSIM_WITH_PARAGLIDING)
    target_link_libraries(windsim-cli PRIVATE windsim::sport_paragliding)
    target_compile_definitions(windsim-cli PRIVATE WINDSIM_WITH_PARAGLIDING=1)
endif()

if(WINDSIM_WITH_TEST_SPORTS)
    target_link_libraries(windsim-cli PRIVATE windsim::sport_drift_point)
    target_compile_definitions(windsim-cli PRIVATE WINDSIM_WITH_TEST_SPORTS=1)
endif()

if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim-cli PRIVATE windsim_compiler_flags)
endif()
