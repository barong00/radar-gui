#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "core/Types.h"

namespace radar {

enum class TrackStatus : std::uint8_t {
    Tentative,  // seen but not yet confirmed; hidden from the operator
    Confirmed,  // updated within the last scan or so
    Coasting,   // confirmed but missed recently; position is a prediction
};

const char* toString(TrackStatus s);

struct Track {
    int internalId{0};
    int trackNumber{0};  // operator-facing number, assigned on confirmation
    TrackStatus status{TrackStatus::Tentative};

    Vec2 position{};
    Vec2 velocity{};
    double created_s{0.0};
    double lastUpdate_s{0.0};
    int hits{0};
    int manoeuvreUpdatesLeft{0};  // > 0 while high filter gains are in use
    int largeResiduals{0};        // consecutive updates with a large residual

    Identity identity{Identity::Unknown};
    bool identityManual{false};
    bool mode5Seen{false};  // ever received an authenticated friendly reply
    std::optional<std::uint16_t> squawk;
    std::optional<double> altitude_ft;
    double rcs_dbsm{0.0};  // estimate from the latest plot

    std::deque<Vec2> history;  // past filtered positions, oldest first

    bool isManoeuvring() const { return manoeuvreUpdatesLeft > 0; }
    bool isDisplayed() const { return status != TrackStatus::Tentative; }
    double speed() const { return velocity.norm(); }
    double heading() const { return headingOf(velocity); }
    Polar polar() const { return toPolar(position); }
    // Predicted position at time t (no update applied).
    Vec2 predict(double t) const { return position + velocity * (t - lastUpdate_s); }
    // 7500 hijack, 7600 radio failure, 7700 general emergency.
    bool isEmergency() const;
};

struct TrackerParams {
    double scanPeriod_s{4.0};

    // Steady-state alpha-beta gains. Early updates use the larger
    // "expanding memory" gains so new tracks converge quickly.
    double alpha{0.5};
    double beta{0.2};

    // Expected sensor accuracy (1 sigma). Used to judge whether a residual
    // is "just noise" or a real manoeuvre.
    double rangeSigma_m{50.0};
    double bearingSigma_deg{0.15};

    // Simple manoeuvre detection: a residual larger than manoeuvreSigmas
    // times the expected measurement noise means the target is probably
    // turning or accelerating, so the filter switches to the high gains
    // below for a few updates to follow it, then relaxes again.
    // One large residual may just be a clutter plot that fell in the gate,
    // so it takes manoeuvreConfirmUpdates in a row to switch.
    // (A light-weight, explainable stand-in for an IMM filter.)
    double manoeuvreSigmas{4.0};
    double manoeuvreMinResidual_m{300.0};  // floor: close in, noise alone is tiny
    double manoeuvreAlpha{0.8};
    double manoeuvreBeta{0.5};
    int manoeuvreHoldUpdates{3};
    int manoeuvreConfirmUpdates{2};

    // Association gates.
    double gateBase_m{1200.0};          // confirmed track, covers noise + small error
    double maxAcceleration_mps2{30.0};  // ~3 g manoeuvre margin, grows with dt^2
    double maxTargetSpeed_mps{700.0};   // bounds the gate of a single-plot track

    int hitsToConfirm{3};
    // Clutter map (simplified): inside this range ground clutter is dense,
    // so a track needs more consecutive hits before the operator sees it.
    double clutterZoneRange_m{10'000.0};
    int hitsToConfirmInClutterZone{5};
    double coastAfterScans{1.5};
    double dropTentativeAfterScans{1.6};
    double dropConfirmedAfterScans{4.5};
    double minUpdateIntervalScans{0.5};  // a track takes at most one plot per scan

    std::size_t historyLength{24};
};

// Single-sensor plot-to-track association and filtering.
//
// Deliberately simple and explainable: greedy global-nearest-neighbour
// association, alpha-beta filtering, M-of-N style confirmation and
// time-based coasting/deletion. docs/DESIGN.md explains why, and what a
// production tracker would do instead (Kalman/IMM, Hungarian/JPDA).
class Tracker {
public:
    explicit Tracker(TrackerParams params = {});

    void process(const SweepData& sweep);
    void reset();

    const std::vector<Track>& tracks() const { return tracks_; }
    const Track* findByTrackNumber(int trackNumber) const;

    // Operator override of identity. std::nullopt returns the track to
    // automatic (IFF-derived) identity. Returns false if no such track.
    bool setManualIdentity(int trackNumber, std::optional<Identity> identity);

    const TrackerParams& params() const { return params_; }
    // Follow a change of the antenna's rotation speed.
    void setScanPeriod(double seconds) { params_.scanPeriod_s = seconds; }

private:
    double gateFor(const Track& t, double dt_s) const;
    int hitsRequiredToConfirm(const Track& t) const;
    double measurementSigma_m(double range_m) const;
    void update(Track& t, const Plot& plot);
    void applyIff(Track& t, const Plot& plot);
    void startTentative(const Plot& plot);
    void maintain(double now_s);

    TrackerParams params_;
    std::vector<Track> tracks_;
    int nextInternalId_{1};
    int nextTrackNumber_{1};
};

}  // namespace radar
