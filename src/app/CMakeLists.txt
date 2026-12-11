find_package(Qt6 REQUIRED COMPONENTS Widgets)

set(CMAKE_AUTOMOC ON)

qt_add_executable(radar_gui
    main.cpp
    Theme.h
    Format.h
    Options.h
    LabelLayout.h       LabelLayout.cpp
    ScopeProjection.h
    RadarEngine.h       RadarEngine.cpp
    PpiWidget.h         PpiWidget.cpp
    TrackTableModel.h   TrackTableModel.cpp
    LogModel.h          LogModel.cpp
    LogPanel.h          LogPanel.cpp
    RadarPanel.h        RadarPanel.cpp
    ClassificationService.h ClassificationService.cpp
    MainWindow.h        MainWindow.cpp
)

target_link_libraries(radar_gui PRIVATE radar_core Qt6::Widgets)

# The classifier model is built into the program, so there is nothing extra
# to install. --model loads another file instead.
qt_add_resources(radar_gui "classifier_model"
    PREFIX "/models"
    BASE "${PROJECT_SOURCE_DIR}/models"
    FILES "${PROJECT_SOURCE_DIR}/models/target_classifier.forest")
target_include_directories(radar_gui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
radar_set_warnings(radar_gui)

set_target_properties(radar_gui PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)

# Smoke test: the whole application starts, runs two simulated minutes
# headless and renders a frame without crashing.
if(RADAR_BUILD_TESTS)
    add_test(NAME gui_smoke
        COMMAND radar_gui --screenshot ${CMAKE_BINARY_DIR}/gui_smoke.png --warmup 120)
    set_tests_properties(gui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 60)
endif()
