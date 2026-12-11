# radar_core: domain logic with no GUI or Qt dependency.
# Keeping it Qt-free means it can be unit tested headless and reused
# behind a different front end (or fed by a real radar) later.

add_library(radar_core STATIC
    Geometry.cpp
    RandomForest.cpp
    Types.cpp
    AlertMonitor.cpp
    EventLog.cpp
    Recording.cpp
    SensorStatus.cpp
    Simulator.cpp
    Scenario.cpp
    SystemMonitor.cpp
    TrackClassifier.cpp
    TrackFeatures.cpp
    Tracker.cpp
)

target_include_directories(radar_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_compile_features(radar_core PUBLIC cxx_std_17)
radar_set_warnings(radar_core)
