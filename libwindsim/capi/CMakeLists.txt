add_library(windsim_capi STATIC
    src/windsim_capi.cpp
)
add_library(windsim::capi ALIAS windsim_capi)

target_compile_features(windsim_capi PUBLIC cxx_std_20)
target_include_directories(windsim_capi PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(windsim_capi PRIVATE
    windsim::core
    windsim::world
)

if(WINDSIM_WITH_PARAGLIDING)
    target_link_libraries(windsim_capi PRIVATE windsim::sport_paragliding)
    target_compile_definitions(windsim_capi PRIVATE WINDSIM_WITH_PARAGLIDING=1)
endif()

if(WINDSIM_WITH_TEST_SPORTS)
    target_link_libraries(windsim_capi PRIVATE windsim::sport_drift_point)
    target_compile_definitions(windsim_capi PRIVATE WINDSIM_WITH_TEST_SPORTS=1)
endif()

if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_capi PRIVATE windsim_compiler_flags)
endif()
