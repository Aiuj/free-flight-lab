add_library(windsim_sport_paragliding STATIC
    src/commands.cpp
    src/paraglider_sport.cpp
    src/routes.cpp
    src/wing_sheet.cpp
)
add_library(windsim::sport_paragliding ALIAS windsim_sport_paragliding)

target_compile_features(windsim_sport_paragliding PUBLIC cxx_std_20)
target_include_directories(windsim_sport_paragliding PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(windsim_sport_paragliding PUBLIC
    windsim::core
    windsim::world
)

if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_sport_paragliding PRIVATE windsim_compiler_flags)
endif()
