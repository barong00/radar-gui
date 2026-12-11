#include <gtest/gtest.h>

#include "core/EventLog.h"
#include "core/Simulator.h"
#include "core/SystemMonitor.h"

using namespace radar;

namespace {

SensorStatus with(Subsystem unit, Health h) {
    SensorStatus s;
    s.set(unit, h);
    return s;
}

Scenario oneStrongTarget() {
    TargetSpec t;
    t.start = {40'000.0, 90.0};
    t.heading_deg = 90.0;  // outbound: not in the MTI blind speed notch
    t.speed_mps = 200.0;
    t.altitude_ft = 20'000.0;
    t.rcs_m2 = 50.0;
    Scenario s;
    s.targets.push_back(t);
    s.minimumTraffic = 0;
    return s;
}

int plotsInOneScan(Simulator& sim) {
    int n = 0;
    const double T = sim.status().settings.rotationPeriod_s;
    for (int i = 0; i < 80; ++i) {
        n += static_cast<int>(sim.advance(T / 80.0).plots.size());
    }
    return n;
}

}  // namespace

TEST(SystemMonitor, FaultRaisesAnAlarmThatStaysUntilAcknowledgedAndRecovered) {
    SystemMonitor m;
    m.update(SensorStatus{}, 0.0);
    EXPECT_TRUE(m.alarms().empty());

    m.update(with(Subsystem::Receiver, Health::Failed), 10.0);
    ASSERT_EQ(m.alarms().size(), 1u);
    EXPECT_EQ(m.alarms()[0].raised_s, 10.0);
    EXPECT_TRUE(m.hasUnacknowledged(Subsystem::Receiver));

    // Recovered before anyone saw it: it stays, marked as recovered.
    m.update(SensorStatus{}, 20.0);
    ASSERT_EQ(m.alarms().size(), 1u);
    EXPECT_TRUE(m.alarms()[0].recovered);
    m.acknowledgeAll();
    EXPECT_TRUE(m.alarms().empty());

    // Acknowledged while still failed: listed until it recovers.
    m.update(with(Subsystem::Receiver, Health::Failed), 30.0);
    m.acknowledgeAll();
    m.update(with(Subsystem::Receiver, Health::Failed), 40.0);
    ASSERT_EQ(m.alarms().size(), 1u);
    EXPECT_FALSE(m.hasUnacknowledged(Subsystem::Receiver));
    m.update(SensorStatus{}, 50.0);
    EXPECT_TRUE(m.alarms().empty());
}

TEST(SystemMonitor, WorseFaultIsANewAlarm) {
    SystemMonitor m;
    m.update(with(Subsystem::Transmitter, Health::Degraded), 0.0);
    m.acknowledgeAll();
    m.update(with(Subsystem::Transmitter, Health::Failed), 5.0);
    ASSERT_EQ(m.alarms().size(), 1u);
    EXPECT_EQ(m.alarms()[0].health, Health::Failed);
    EXPECT_EQ(m.alarms()[0].raised_s, 5.0);
    EXPECT_FALSE(m.alarms()[0].acknowledged);
}

TEST(SystemMonitor, EventLogRecordsAlarmsAndSettings) {
    SystemMonitor m;
    EventLog log;
    const auto observe = [&](const SensorStatus& s, double t) {
        m.update(s, t);
        log.observeSystem(s.settings, m.alarms(), t);
    };
    observe(SensorStatus{}, 0.0);
    SensorStatus standby;
    standby.settings.mode = RadarMode::Standby;
    observe(standby, 1.0);
    observe(with(Subsystem::Antenna, Health::Failed), 2.0);  // also back to Operate
    m.acknowledgeAll();
    log.observeSystem(SensorStatus{}.settings, m.alarms(), 3.0);
    observe(SensorStatus{}, 4.0);

    std::vector<EventType> types;
    for (const LogEntry& e : log.events()) {
        EXPECT_EQ(e.trackNumber, 0);
        types.push_back(e.type);
    }
    EXPECT_EQ(types, (std::vector<EventType>{EventType::RadarConfigured,
                                             EventType::RadarConfigured, EventType::AlertRaised,
                                             EventType::AlertAcknowledged,
                                             EventType::AlertCleared}));
    EXPECT_TRUE(log.events()[2].isAlert());
    EXPECT_EQ(log.events()[1].settings->mode, RadarMode::Operate);
}

TEST(SimulatorStatus, AcceptsOnlyTheOfferedSettings) {
    Simulator sim(RadarParams{}, oneStrongTarget(), 1);
    const SensorCapabilities allowed = sim.capabilities();
    ASSERT_TRUE(allowed.configurable());
    EXPECT_EQ(allowed.ranges_m.back(), RadarParams{}.maxRange_m);

    RadarSettings s = sim.status().settings;
    s.rotationPeriod_s = allowed.rotationPeriods_s.back();
    EXPECT_TRUE(sim.configure(s));
    EXPECT_EQ(sim.status().settings.rotationPeriod_s, allowed.rotationPeriods_s.back());

    RadarSettings bad = s;
    bad.range_m = 12'345.0;
    EXPECT_FALSE(sim.configure(bad));
    EXPECT_EQ(sim.status().settings, s);
}

TEST(SimulatorStatus, StandbyAndFailuresStopDetection) {
    Simulator sim(RadarParams{}, oneStrongTarget(), 1);
    EXPECT_GT(plotsInOneScan(sim), 0);

    RadarSettings standby = sim.status().settings;
    standby.mode = RadarMode::Standby;
    ASSERT_TRUE(sim.configure(standby));
    EXPECT_EQ(plotsInOneScan(sim), 0);
    standby.mode = RadarMode::Operate;
    ASSERT_TRUE(sim.configure(standby));
    EXPECT_GT(plotsInOneScan(sim), 0);

    for (Subsystem unit : kSubsystems) {
        sim.simulateFault(unit, Health::Failed);
        EXPECT_EQ(plotsInOneScan(sim), 0) << toString(unit);
        sim.simulateFault(unit, Health::Ok);
    }
    EXPECT_GT(plotsInOneScan(sim), 0);
}

TEST(SimulatorStatus, FailedAntennaStopsTurning) {
    Simulator sim(RadarParams{}, oneStrongTarget(), 1);
    sim.advance(1.0);
    sim.simulateFault(Subsystem::Antenna, Health::Failed);
    const double bearing = sim.antennaBearing();
    EXPECT_EQ(sim.advance(1.0).sweep_deg, 0.0);
    EXPECT_EQ(sim.antennaBearing(), bearing);
}

TEST(SimulatorStatus, ShortRangeAndSlowAntennaDetectBetter) {
    RadarParams p;
    p.falseAlarmsPerScan = 0.0;  // the first plot must be the target's
    p.groundClutterPerScan = 0.0;
    Simulator sim(p, oneStrongTarget(), 1);
    const SensorCapabilities allowed = sim.capabilities();
    // Same target, different settings: compare the detection probability
    // implied by the SNR of a detected plot.
    const auto snrOfFirstPlot = [](Simulator& s) {
        for (int i = 0; i < 400; ++i) {
            const SweepData d = s.advance(0.05);
            if (!d.plots.empty()) {
                return d.plots.front().snr_db;
            }
        }
        return -1e9;
    };
    const double normal = snrOfFirstPlot(sim);

    Simulator shortRange(p, oneStrongTarget(), 1);
    ASSERT_TRUE(shortRange.configure({RadarMode::Operate, p.rotationPeriod_s, allowed.ranges_m[1]}));
    EXPECT_NEAR(snrOfFirstPlot(shortRange) - normal,
                10.0 * std::log10(p.maxRange_m / allowed.ranges_m[1]), 0.5);

    Simulator degraded(p, oneStrongTarget(), 1);
    degraded.simulateFault(Subsystem::Receiver, Health::Degraded);
    EXPECT_NEAR(snrOfFirstPlot(degraded) - normal, -kDegradedPowerLoss_db, 0.5);
}
