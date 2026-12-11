cmake_minimum_required(VERSION 3.21)

project(RadarGui
    VERSION 0.1.0
    DESCRIPTION "Air surveillance radar operator display (PPI) with simulator and tracker"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(RADAR_BUILD_GUI   "Build the Qt operator display" ON)
option(RADAR_BUILD_TESTS "Build unit tests"              ON)
option(RADAR_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# One place for warning flags, applied per target via radar_set_warnings().
function(radar_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
        if(RADAR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
            -Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual)
        if(RADAR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

if(RADAR_BUILD_TESTS)
    enable_testing()
endif()

add_subdirectory(src/core)

if(RADAR_BUILD_GUI)
    add_subdirectory(src/app)
endif()

if(RADAR_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# Headless evaluation tool for tracker tuning (no Qt needed).
add_executable(radar_eval tools/TrackerEval.cpp)
target_link_libraries(radar_eval PRIVATE radar_core)
radar_set_warnings(radar_eval)

# Synthetic training data for the target classifier (see ml/README.md).
add_executable(radar_dataset tools/DatasetGen.cpp)
target_link_libraries(radar_dataset PRIVATE radar_core)
radar_set_warnings(radar_dataset)
