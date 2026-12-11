#include <gtest/gtest.h>

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QSlider>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QToolBar>

#include "app/LogPanel.h"
#include "app/MainWindow.h"
#include "app/PpiWidget.h"
#include "app/RadarEngine.h"
#include "app/RadarPanel.h"

using radar::Health;
using radar::Subsystem;

namespace {

struct RadarControlTest : ::testing::Test {
    RadarControlTest() : window(2026u), engine(window.engine()) {
        engine.detachFromWallClock();
        window.resize(1400, 900);
    }

    QString statusBarText() const {
        return window.statusBar()->findChildren<QLabel*>().first()->text();
    }

    MainWindow window;
    RadarEngine& engine;
};

int displayedTracks(const RadarEngine& engine) {
    int n = 0;
    for (const auto& t : engine.tracker().tracks()) {
        n += t.isDisplayed() ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST_F(RadarControlTest, StandbyStopsTheRadarAndIsLogged) {
    engine.fastForward(60.0);
    ASSERT_GT(displayedTracks(engine), 0);

    radar::RadarSettings s = engine.sensor().status().settings;
    s.mode = radar::RadarMode::Standby;
    ASSERT_TRUE(engine.configureRadar(s));
    engine.fastForward(30.0);  // longer than tracks survive without plots
    EXPECT_EQ(displayedTracks(engine), 0);
    EXPECT_TRUE(engine.recentPlots().empty());
    EXPECT_EQ(engine.log().events().back().type, radar::EventType::TrackLost);
    bool logged = false;
    for (const auto& e : engine.log().events()) {
        logged |= e.type == radar::EventType::RadarConfigured;
    }
    EXPECT_TRUE(logged);

    // A value the radar does not offer is refused.
    s.mode = radar::RadarMode::Operate;
    s.rotationPeriod_s = 3.3;
    EXPECT_FALSE(engine.configureRadar(s));
    EXPECT_EQ(engine.sensor().status().settings.mode, radar::RadarMode::Standby);
}

TEST_F(RadarControlTest, FaultRaisesAnAlarmThatAckAllAcknowledges) {
    engine.fastForward(30.0);
    ASSERT_TRUE(engine.simulateFault(Subsystem::Transmitter, Health::Failed));
    EXPECT_TRUE(engine.systemAlarms().hasUnacknowledged(Subsystem::Transmitter));
    EXPECT_TRUE(statusBarText().contains("TRANSMITTER FAILED"));

    engine.acknowledgeAllAlerts();
    EXPECT_FALSE(engine.systemAlarms().hasUnacknowledged(Subsystem::Transmitter));
    EXPECT_FALSE(statusBarText().contains("TRANSMITTER"));

    engine.simulateFault(Subsystem::Transmitter, Health::Ok);
    EXPECT_TRUE(engine.systemAlarms().alarms().empty());
}

TEST_F(RadarControlTest, PanelSendsTheOperatorsChoices) {
    auto* panel = window.findChild<RadarPanel*>();
    ASSERT_NE(panel, nullptr);
    const auto boxes = panel->findChildren<QComboBox*>();
    ASSERT_EQ(boxes.size(), 3 + 4);  // mode, antenna, range, one fault box per unit

    QComboBox* rotation = boxes[1];
    const int fastest = rotation->count() - 1;
    rotation->setCurrentIndex(fastest);
    emit rotation->activated(fastest);
    EXPECT_EQ(engine.sensor().status().settings.rotationPeriod_s,
              rotation->itemData(fastest).toDouble());

    QComboBox* receiverFault = boxes[3 + 2];
    receiverFault->setCurrentIndex(1);
    emit receiverFault->activated(1);
    EXPECT_EQ(engine.sensor().status().of(Subsystem::Receiver), Health::Degraded);
}

TEST_F(RadarControlTest, SavedRecordingReplaysAndLiveContinuesAfterwards) {
    engine.fastForward(120.0);
    engine.simulateFault(Subsystem::SignalProcessor, Health::Degraded);
    engine.fastForward(30.0);
    window.scope().setSelectedTrack(1);

    QTemporaryDir dir;
    const QString path = dir.filePath("session.radarrec");
    ASSERT_EQ(window.saveRecording(path), QString());
    const double liveTime = engine.now();
    const auto liveTracks = displayedTracks(engine);

    ASSERT_EQ(window.openRecording(path), QString());
    EXPECT_TRUE(engine.isReplay());
    EXPECT_EQ(engine.now(), 0.0);
    EXPECT_EQ(window.scope().selectedTrack(), 0);
    EXPECT_FALSE(engine.simulateFault(Subsystem::Antenna, Health::Failed));  // nothing to change

    // The replay ends with the same picture as the live one.
    engine.fastForward(1000.0);
    EXPECT_TRUE(engine.replayFinished());
    EXPECT_NEAR(engine.now(), liveTime, 1e-6);
    EXPECT_EQ(displayedTracks(engine), liveTracks);
    EXPECT_EQ(engine.sensor().status().of(Subsystem::SignalProcessor), Health::Degraded);

    // Back in time: computed again from the start.
    engine.seekReplay(60.0);
    EXPECT_NEAR(engine.now(), 60.0, 1e-6);
    EXPECT_EQ(engine.sensor().status().of(Subsystem::SignalProcessor), Health::Ok);
    EXPECT_GT(displayedTracks(engine), 0);

    window.findChild<QToolBar*>("replayBar")->actions().last()->trigger();  // Back to live
    EXPECT_FALSE(engine.isReplay());
    EXPECT_NEAR(engine.now(), liveTime, 1e-6);
    EXPECT_EQ(displayedTracks(engine), liveTracks);
}

TEST_F(RadarControlTest, DamagedRecordingIsRefusedWithAReason) {
    QTemporaryDir dir;
    const QString path = dir.filePath("bad.radarrec");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("radar-recording,2\nstart,0\nstate,0,0,1,4,150000,0,0,0,0\n");
    file.close();
    const QString error = window.openRecording(path);
    EXPECT_TRUE(error.contains("incomplete")) << error.toStdString();
    EXPECT_FALSE(engine.isReplay());
    EXPECT_FALSE(window.openRecording(dir.filePath("missing.radarrec")).isEmpty());
}
