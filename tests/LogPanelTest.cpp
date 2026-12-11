#include <gtest/gtest.h>

#include <QApplication>
#include <QCheckBox>
#include <QScrollBar>
#include <QTableView>

#include <memory>

#include "app/LogModel.h"
#include "app/LogPanel.h"
#include "app/RadarEngine.h"
#include "core/Simulator.h"

namespace {

RadarEngine::SensorFactory simulator() {
    return [] {
        return std::make_unique<radar::Simulator>(radar::RadarParams{}, radar::defaultScenario(),
                                                  2026u);
    };
}

struct LogPanelTest : ::testing::Test {
    LogPanelTest() : engine(simulator()) { engine.detachFromWallClock(); }
    RadarEngine engine;
};

}  // namespace

TEST_F(LogPanelTest, EventsAreLoggedWhenTheyHappenDuringFastForward) {
    engine.fastForward(120.0);
    const auto& events = engine.log().events();
    ASSERT_FALSE(events.empty());
    EXPECT_LT(events.front().time_s, 30.0);
    bool alertBeforeEnd = false;
    for (const auto& e : events) {
        alertBeforeEnd |= e.type == radar::EventType::AlertRaised && e.time_s < 100.0;
    }
    EXPECT_TRUE(alertBeforeEnd);
}

TEST_F(LogPanelTest, ModelMirrorsTheLogAcrossRestart) {
    LogModel events(engine, LogModel::kAllTracks);
    LogModel track(engine, 1);
    const auto expectSame = [&] {
        events.refreshNow();
        track.refreshNow();
        EXPECT_EQ(events.rowCount(), static_cast<int>(engine.log().events().size()));
        const auto* record = engine.log().track(1);
        EXPECT_EQ(track.rowCount(), record ? static_cast<int>(record->entries.size()) : 0);
    };
    engine.fastForward(60.0);
    expectSame();
    EXPECT_GT(track.rowCount(), 5);
    engine.fastForward(60.0);
    expectSame();
    engine.restart(simulator());
    expectSame();
    EXPECT_EQ(events.rowCount(), 0);
    engine.fastForward(30.0);
    expectSame();
    EXPECT_GT(events.rowCount(), 0);
}

TEST_F(LogPanelTest, FollowsOneTrackAndKeepsItUntilReset) {
    LogPanel panel(engine);
    engine.fastForward(60.0);
    panel.followTrack(1);
    EXPECT_EQ(panel.currentIndex(), 1);
    EXPECT_EQ(panel.tabText(1), "Track 0001");
    auto* table = panel.widget(1)->findChild<QTableView*>();
    ASSERT_NE(table, nullptr);
    ASSERT_GT(table->model()->rowCount(), 0);
    for (int r = 0; r < table->model()->rowCount(); ++r) {
        EXPECT_EQ(table->model()->index(r, 0).data(LogModel::TrackNumberRole).toInt(), 1);
    }
    engine.restart(simulator());
    panel.reset();
    EXPECT_EQ(panel.currentIndex(), 0);
    EXPECT_EQ(panel.tabText(1), "Track");
    EXPECT_EQ(table->model()->rowCount(), 0);
}

TEST_F(LogPanelTest, AlertsOnlyHidesOtherEvents) {
    LogPanel panel(engine);
    engine.fastForward(120.0);
    panel.reset();  // refreshes the event page at once
    auto* table = panel.widget(0)->findChild<QTableView*>();
    const int all = table->model()->rowCount();
    panel.widget(0)->findChild<QCheckBox*>()->setChecked(true);
    const int alerts = table->model()->rowCount();
    EXPECT_GT(alerts, 0);
    EXPECT_LT(alerts, all);
    panel.widget(0)->findChild<QCheckBox*>()->setChecked(false);
    EXPECT_EQ(table->model()->rowCount(), all);
}

TEST_F(LogPanelTest, ShowsNewestRowUnlessScrolledUp) {
    LogPanel panel(engine);
    panel.resize(500, 250);
    panel.show();
    engine.fastForward(120.0);
    panel.followTrack(1);
    QApplication::processEvents();
    QScrollBar* bar = panel.widget(1)->findChild<QTableView*>()->verticalScrollBar();
    ASSERT_GT(bar->maximum(), 0);
    EXPECT_EQ(bar->value(), bar->maximum());

    bar->setValue(2);
    engine.fastForward(60.0);
    panel.followTrack(1);
    QApplication::processEvents();
    EXPECT_EQ(bar->value(), 2);

    bar->setValue(bar->maximum());
    const int before = bar->maximum();
    engine.fastForward(60.0);
    panel.followTrack(1);
    QApplication::processEvents();
    EXPECT_GT(bar->maximum(), before);
    EXPECT_EQ(bar->value(), bar->maximum());
}
