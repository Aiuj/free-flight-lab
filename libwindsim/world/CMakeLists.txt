add_library(windsim_world STATIC
    src/atmosphere.cpp
    src/breeze.cpp
    src/site_manifest.cpp
    src/terrain.cpp
    src/thermals.cpp
    src/wind.cpp
)
add_library(windsim::world ALIAS windsim_world)

target_compile_features(windsim_world PUBLIC cxx_std_20)
target_include_directories(windsim_world PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)
target_link_libraries(windsim_world PUBLIC windsim::core)

if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_world PRIVATE windsim_compiler_flags)
endif()
