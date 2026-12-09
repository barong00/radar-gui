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
    AlertMonitorTest.cpp
    GeometryTest.cpp
    SimulatorTest.cpp
    TrackerTest.cpp
)
target_link_libraries(radar_core_tests PRIVATE radar_core GTest::gtest_main)
radar_set_warnings(radar_core_tests)

include(GoogleTest)
gtest_discover_tests(radar_core_tests)

# Display arithmetic is tested only when the Qt front end is built; it needs
# QtCore value types (QPointF) but no widgets or display.
if(RADAR_BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Core)
    add_executable(radar_display_tests ScopeProjectionTest.cpp)
    target_include_directories(radar_display_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(radar_display_tests PRIVATE radar_core Qt6::Core GTest::gtest_main)
    radar_set_warnings(radar_display_tests)
    gtest_discover_tests(radar_display_tests)
endif()
