add_library(windsim_core STATIC
    src/hash.cpp
    src/json_mini.cpp
    src/math.cpp
    src/recording.cpp
    src/session.cpp
    src/sport.cpp
)
add_library(windsim::core ALIAS windsim_core)

target_compile_features(windsim_core PUBLIC cxx_std_20)
target_include_directories(windsim_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

if(TARGET windsim_compiler_flags)
    target_link_libraries(windsim_core PRIVATE windsim_compiler_flags)
endif()
