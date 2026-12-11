#include <gtest/gtest.h>

#include "app/LogPanel.h"
#include "app/MainWindow.h"
#include "app/PpiWidget.h"
#include "app/RadarEngine.h"

TEST(MainWindow, LogFollowsTheSelectedTrackAndKeepsItAfterLoss) {
    MainWindow window(2026u);
    RadarEngine& engine = window.engine();
    engine.detachFromWallClock();
    auto* log = window.findChild<LogPanel*>();
    ASSERT_NE(log, nullptr);

    engine.fastForward(60.0);
    window.scope().setSelectedTrack(2);
    EXPECT_EQ(log->followedTrack(), 2);

    // Double-click on an event of a live track selects it on the scope too.
    emit log->trackActivated(1);
    EXPECT_EQ(window.scope().selectedTrack(), 1);
    EXPECT_EQ(log->followedTrack(), 1);

    // Run until some track is lost: its record can still be opened.
    int lost = 0;
    for (int i = 0; i < 200 && lost == 0; ++i) {
        engine.fastForward(10.0);
        for (const auto& e : engine.log().events()) {
            lost = e.type == radar::EventType::TrackLost ? e.trackNumber : lost;
        }
    }
    ASSERT_NE(lost, 0);
    window.scope().setSelectedTrack(0);
    emit log->trackActivated(lost);
    EXPECT_EQ(window.scope().selectedTrack(), 0);  // nothing left to select
    EXPECT_EQ(log->followedTrack(), lost);
    EXPECT_TRUE(log->tabText(1).endsWith("(lost)"));
}
