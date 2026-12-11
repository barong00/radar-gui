#include "core/Scenario.h"

namespace radar {

namespace {

constexpr double kKm = 1000.0;

// Builder helper keeps the scenario table below readable.
TargetSpec make(TargetKind kind, double range_km, double bearing_deg, double heading_deg,
                double speed_mps, double altitude_ft, double rcs_m2) {
    TargetSpec t;
    t.kind = kind;
    t.start = {range_km * kKm, bearing_deg};
    t.heading_deg = heading_deg;
    t.speed_mps = speed_mps;
    t.altitude_ft = altitude_ft;
    t.rcs_m2 = rcs_m2;
    return t;
}

}  // namespace

Scenario defaultScenario() {
    Scenario s;

    // Civil airliner crossing west to east at FL350.
    auto a1 = make(TargetKind::Airliner, 125, 268, 88, 235, 35000, 40);
    a1.squawk = std::uint16_t{2341};
    s.targets.push_back(a1);

    // Civil airliner inbound from the north-east, FL280.
    auto a2 = make(TargetKind::Airliner, 135, 42, 220, 225, 28000, 35);
    a2.squawk = std::uint16_t{4521};
    s.targets.push_back(a2);

    // Airliner squawking 7700 (general emergency).
    auto a3 = make(TargetKind::Airliner, 95, 305, 128, 190, 14000, 35);
    a3.squawk = std::uint16_t{7700};
    s.targets.push_back(a3);

    // Friendly fighter: straight, then a hard right turn, then straight.
    auto f1 = make(TargetKind::Fighter, 70, 205, 20, 290, 22000, 3);
    f1.squawk = std::uint16_t{4001};
    f1.mode5 = true;
    f1.turnRate_dps = 3.0;
    f1.turnStart_s = 40.0;
    f1.turnEnd_s = 100.0;
    s.targets.push_back(f1);

    // Friendly patrol aircraft holding in a continuous orbit to the north.
    auto f2 = make(TargetKind::BusinessJet, 55, 2, 90, 150, 18000, 10);
    f2.squawk = std::uint16_t{4002};
    f2.mode5 = true;
    f2.turnRate_dps = 1.2;
    s.targets.push_back(f2);

    // Civil helicopter, low and slow, close in.
    auto h1 = make(TargetKind::Helicopter, 22, 300, 125, 60, 1500, 8);
    h1.rcsFluctuation_db = 4.0;
    h1.squawk = std::uint16_t{7000};
    s.targets.push_back(h1);

    // Silent, low-level fast mover inbound from the south: no IFF reply, and
    // at 300 ft it stays below the radar horizon until ~55 km - a "pop-up".
    auto u1 = make(TargetKind::Fighter, 115, 165, 342, 260, 300, 2);
    s.targets.push_back(u1);

    // Small drone: tiny RCS, so detection is intermittent and the track
    // regularly coasts. Shows the operator how confidence is presented.
    auto d1 = make(TargetKind::SmallDrone, 33, 72, 250, 25, 800, 0.02);
    s.targets.push_back(d1);

    s.minimumTraffic = 12;
    return s;
}

TargetSpec randomInboundTarget(std::mt19937& rng, double maxRange_m) {
    std::uniform_real_distribution<double> bearing(0.0, 360.0);
    std::uniform_real_distribution<double> courseOffset(-40.0, 40.0);
    std::uniform_real_distribution<double> speed(120.0, 250.0);
    std::uniform_int_distribution<int> flightLevel(100, 390);
    std::uniform_real_distribution<double> rcs(10.0, 50.0);
    std::uniform_int_distribution<int> octalDigit(0, 7);
    std::uniform_int_distribution<int> firstDigit(1, 6);  // avoid 0xxx and 7xxx special codes
    std::bernoulli_distribution silent(0.1);

    TargetSpec t;
    t.kind = TargetKind::Airliner;
    const double b = bearing(rng);
    t.start = {maxRange_m * 0.98, b};
    // Heading back towards the radar (reciprocal of the bearing) plus a spread
    // so traffic crosses the scope rather than all converging on the centre.
    t.heading_deg = normalizeBearing(b + 180.0 + courseOffset(rng));
    t.speed_mps = speed(rng);
    t.altitude_ft = flightLevel(rng) * 100.0;
    t.rcs_m2 = rcs(rng);
    if (!silent(rng)) {
        const int code = firstDigit(rng) * 1000 + octalDigit(rng) * 100 + octalDigit(rng) * 10 +
                         octalDigit(rng);
        t.squawk = static_cast<std::uint16_t>(code);
    }
    return t;
}

}  // namespace radar
