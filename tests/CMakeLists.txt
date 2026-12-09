find_package(GTest QUIET)
if(NOT GTest_FOUND)
    # Fallback for machines without a system GoogleTest (e.g. Windows).
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(radar_core_tests
    GeometryTest.cpp
    SimulatorTest.cpp
    TrackerTest.cpp
)
target_link_libraries(radar_core_tests PRIVATE radar_core GTest::gtest_main)
radar_set_warnings(radar_core_tests)

include(GoogleTest)
gtest_discover_tests(radar_core_tests)
