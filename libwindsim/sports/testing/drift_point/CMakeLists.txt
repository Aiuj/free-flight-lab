add_library(windsim_sport_drift_point STATIC
    src/drift_point_sport.cpp
)
add_library(windsim::sport_drift_point ALIAS windsim_sport_drift_point)

target_compile_features(windsim_sport_drift_point PUBLIC cxx_std_20)
target_include_directories(windsim_sport_drift_point PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(windsim_sport_drift_point PUBLIC
    windsim::core
    windsim::world
)

if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_sport_drift_point PRIVATE windsim_compiler_flags)
endif()
