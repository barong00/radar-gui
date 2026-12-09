// Offline evaluation of the simulator + tracker pipeline.
//
// Runs the default scenario for several seeds without any GUI and reports
// how well confirmed tracks match ground truth. Used to tune TrackerParams
// and to back up the numbers quoted in docs/DESIGN.md.
//
//   radar_eval [seeds=20] [minutes=10]

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <cmath>
#include <map>

#include "core/Simulator.h"
#include "core/Tracker.h"

using namespace radar;

int main(int argc, char** argv) {
    const int seeds = argc > 1 ? std::atoi(argv[1]) : 20;
    const double minutes = argc > 2 ? std::atof(argv[2]) : 10.0;
    constexpr double dt = 0.05;
    constexpr double kMatch_m = 2'000.0;
    constexpr double kEvalEvery_s = 4.0;

    long falseNear = 0;
    long trackBreaks = 0;
    long samples = 0, matched = 0, falseTracks = 0, displayed = 0;
    double sqErr = 0.0, sqSpeedErr = 0.0;

    for (int seed = 1; seed <= seeds; ++seed) {
        Simulator sim(RadarParams{}, defaultScenario(), static_cast<std::uint32_t>(seed));
        Tracker tracker;
        std::map<int, int> heldBy;  // truth id -> track number last matched
        double nextEval = 60.0;  // allow one minute to initialise
        const long steps = std::lround(minutes * 60.0 / dt);
        for (long i = 0; i < steps; ++i) {
            tracker.process(sim.advance(dt));
            if (sim.currentTime() < nextEval) {
                continue;
            }
            nextEval += kEvalEvery_s;
            const auto truth = sim.groundTruth();

            for (const auto& tgt : truth) {
                const double horizon = radarHorizon_m(sim.params().antennaHeight_m,
                                                      tgt.altitude_ft * 0.3048);
                if (tgt.position.norm() > sim.params().maxRange_m * 0.95 ||
                    tgt.position.norm() > horizon) {
                    continue;  // still entering coverage, or below the horizon
                }
                ++samples;
                double best = std::numeric_limits<double>::max();
                const Track* bestTrack = nullptr;
                for (const auto& t : tracker.tracks()) {
                    if (!t.isDisplayed()) continue;
                    const double d = (t.predict(sim.currentTime()) - tgt.position).norm();
                    if (d < best) { best = d; bestTrack = &t; }
                }
                if (bestTrack && best < kMatch_m) {
                    auto it = heldBy.find(tgt.id);
                    if (it != heldBy.end() && it->second != bestTrack->trackNumber) {
                        ++trackBreaks;  // same aircraft, different track number
                    }
                    heldBy[tgt.id] = bestTrack->trackNumber;
                    ++matched;
                    sqErr += best * best;
                    const double se = bestTrack->speed() - tgt.velocity.norm();
                    sqSpeedErr += se * se;
                }
            }
            for (const auto& t : tracker.tracks()) {
                if (!t.isDisplayed()) continue;
                ++displayed;
                bool near = false;
                for (const auto& tgt : truth) {
                    near = near || (t.predict(sim.currentTime()) - tgt.position).norm() < kMatch_m;
                }
                falseTracks += near ? 0 : 1;
                if (!near && t.position.norm() < 10'000) ++falseNear;
            }
        }
    }

    std::printf("seeds=%d minutes=%.1f\n", seeds, minutes);
    std::printf("track coverage      : %.1f %% of target-samples held by a confirmed track\n",
                100.0 * static_cast<double>(matched) / static_cast<double>(samples));
    std::printf("position RMS error  : %.0f m\n", std::sqrt(sqErr / static_cast<double>(matched)));
    std::printf("speed RMS error     : %.1f m/s\n", std::sqrt(sqSpeedErr / static_cast<double>(matched)));
    std::printf("false track ratio   : %.2f %% of displayed track-samples\n",
                100.0 * static_cast<double>(falseTracks) / static_cast<double>(displayed));
    std::printf("  of which < 10 km  : %.2f %%\n",
                100.0 * static_cast<double>(falseNear) / static_cast<double>(displayed));
    std::printf("track breaks        : %.2f per target-hour\n",
                static_cast<double>(trackBreaks) /
                    (static_cast<double>(samples) * kEvalEvery_s / 3600.0));
    return 0;
}
