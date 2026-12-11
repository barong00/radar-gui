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
    EventLogTest.cpp
    GeometryTest.cpp
    RecordingTest.cpp
    SimulatorTest.cpp
    SystemMonitorTest.cpp
    ClassifierTest.cpp
    TrackerTest.cpp
)
target_link_libraries(radar_core_tests PRIVATE radar_core GTest::gtest_main)
# The trained model and the reference outputs written by ml/train.py.
target_compile_definitions(radar_core_tests PRIVATE
    RADAR_MODEL_FILE="${PROJECT_SOURCE_DIR}/models/target_classifier.forest"
    RADAR_REFERENCE_FILE="${PROJECT_SOURCE_DIR}/tests/data/classifier_reference.csv")
radar_set_warnings(radar_core_tests)

include(GoogleTest)
gtest_discover_tests(radar_core_tests)

# Display arithmetic is tested only when the Qt front end is built; it needs
# QtCore value types (QPointF) but no widgets or display.
if(RADAR_BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Core)
    add_executable(radar_display_tests
        FormatTest.cpp
        LabelLayoutTest.cpp
        OptionsTest.cpp
        ScopeProjectionTest.cpp
        ${PROJECT_SOURCE_DIR}/src/app/LabelLayout.cpp
    )
    target_include_directories(radar_display_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(radar_display_tests PRIVATE radar_core Qt6::Core GTest::gtest_main)
    radar_set_warnings(radar_display_tests)
    gtest_discover_tests(radar_display_tests)

    # Widget behaviour, rendered with Qt's offscreen platform.
    find_package(Qt6 REQUIRED COMPONENTS Widgets)
    add_executable(radar_widget_tests
        LogPanelTest.cpp
        MainWindowTest.cpp
        PpiWidgetTest.cpp
        RadarControlTest.cpp
        ClassificationWidgetTest.cpp
        ${PROJECT_SOURCE_DIR}/src/app/LabelLayout.cpp
        ${PROJECT_SOURCE_DIR}/src/app/LogModel.cpp
        ${PROJECT_SOURCE_DIR}/src/app/LogModel.h
        ${PROJECT_SOURCE_DIR}/src/app/LogPanel.cpp
        ${PROJECT_SOURCE_DIR}/src/app/LogPanel.h
        ${PROJECT_SOURCE_DIR}/src/app/MainWindow.cpp
        ${PROJECT_SOURCE_DIR}/src/app/MainWindow.h
        ${PROJECT_SOURCE_DIR}/src/app/PpiWidget.cpp
        ${PROJECT_SOURCE_DIR}/src/app/PpiWidget.h
        ${PROJECT_SOURCE_DIR}/src/app/RadarEngine.cpp
        ${PROJECT_SOURCE_DIR}/src/app/RadarEngine.h
        ${PROJECT_SOURCE_DIR}/src/app/RadarPanel.cpp
        ${PROJECT_SOURCE_DIR}/src/app/ClassificationService.cpp
        ${PROJECT_SOURCE_DIR}/src/app/ClassificationService.h
        ${PROJECT_SOURCE_DIR}/src/app/RadarPanel.h
        ${PROJECT_SOURCE_DIR}/src/app/TrackTableModel.cpp
        ${PROJECT_SOURCE_DIR}/src/app/TrackTableModel.h
    )
    set_target_properties(radar_widget_tests PROPERTIES AUTOMOC ON)
    target_include_directories(radar_widget_tests PRIVATE ${PROJECT_SOURCE_DIR}/src)
    target_link_libraries(radar_widget_tests PRIVATE radar_core Qt6::Widgets GTest::gtest)
    qt_add_resources(radar_widget_tests "classifier_model"
        PREFIX "/models"
        BASE "${PROJECT_SOURCE_DIR}/models"
        FILES "${PROJECT_SOURCE_DIR}/models/target_classifier.forest")
    radar_set_warnings(radar_widget_tests)
    gtest_discover_tests(radar_widget_tests)
endif()
