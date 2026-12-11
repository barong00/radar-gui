#include "core/Recording.h"

#include <algorithm>
#include <istream>
#include <limits>
#include <locale>
#include <ostream>
#include <sstream>
#include <utility>
#include <vector>

namespace radar {

double SensorState::bearingAt(double time) const {
    if (!status.antennaTurning()) {
        return antennaBearing_deg;
    }
    return normalizeBearing(antennaBearing_deg +
                            360.0 * (time - time_s) / status.settings.rotationPeriod_s);
}

// --------------------------------------------------------------- recorder

void Recorder::observe(const SweepData& sweep, const SensorStatus& status) {
    if (recording_.empty()) {
        recording_.start_s = sweep.startTime_s;
    }
    if (recording_.empty() || recording_.states.back().status != status) {
        recording_.states.push_back({sweep.startTime_s, sweep.startBearing_deg, status});
    }
    recording_.plots.insert(recording_.plots.end(), sweep.plots.begin(), sweep.plots.end());
    recording_.end_s = sweep.endTime_s;
    discardOld();
}

void Recorder::discardOld() {
    const double start = recording_.end_s - maxDuration_s_;
    if (start <= recording_.start_s) {
        return;
    }
    recording_.start_s = start;
    while (!recording_.plots.empty() && recording_.plots.front().time_s <= start) {
        recording_.plots.pop_front();
    }
    while (recording_.states.size() > 1 && recording_.states[1].time_s <= start) {
        recording_.states.pop_front();
    }
}

// ------------------------------------------------------------ file format

namespace {

constexpr const char* kHeader = "radar-recording,2";

std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t from = 0;
    for (;;) {
        const std::size_t comma = line.find(',', from);
        fields.push_back(line.substr(from, comma - from));
        if (comma == std::string::npos) {
            return fields;
        }
        from = comma + 1;
    }
}

// Reads the fields of one line in order and remembers if any was wrong.
class FieldReader {
public:
    explicit FieldReader(const std::vector<std::string>& fields) : fields_(fields) {}

    // Number within [min, max]. NaN and infinity are rejected.
    double number(double min, double max) {
        const std::string text = next();
        std::istringstream in(text);
        in.imbue(std::locale::classic());
        double value = 0.0;
        if (!(in >> std::noskipws >> value) || in.peek() != std::istringstream::traits_type::eof() ||
            !(value >= min && value <= max)) {
            ok_ = false;
            return min;
        }
        return value;
    }
    int integer(int min, int max) {
        const double value = number(min, max);
        const int whole = static_cast<int>(value);
        ok_ = ok_ && static_cast<double>(whole) == value;
        return whole;
    }
    bool skipEmpty() {
        if (at_ < fields_.size() && fields_[at_].empty()) {
            ++at_;
            return true;
        }
        return false;
    }
    // All fields were valid and none is left over.
    bool complete() const { return ok_ && at_ == fields_.size(); }

private:
    std::string next() {
        if (at_ >= fields_.size()) {
            ok_ = false;
            return {};
        }
        return fields_[at_++];
    }

    const std::vector<std::string>& fields_;
    std::size_t at_{1};  // field 0 is the record type
    bool ok_{true};
};

constexpr double kMaxTime_s = 1e8;  // about three years
constexpr double kMaxRange_m = 1e6;

bool readState(FieldReader& f, SensorState& s) {
    s.time_s = f.number(0.0, kMaxTime_s);
    s.antennaBearing_deg = f.number(0.0, 360.0);
    s.status.settings.mode = static_cast<RadarMode>(f.integer(0, 1));
    s.status.settings.rotationPeriod_s = f.number(0.5, 120.0);
    s.status.settings.range_m = f.number(1'000.0, kMaxRange_m);
    for (Subsystem unit : kSubsystems) {
        s.status.set(unit, static_cast<Health>(f.integer(0, 2)));
    }
    return f.complete();
}

bool readPlot(FieldReader& f, Plot& p) {
    p.time_s = f.number(0.0, kMaxTime_s);
    p.polar.range_m = f.number(0.0, kMaxRange_m);
    p.polar.bearing_deg = f.number(0.0, 360.0);
    p.position = toCartesian(p.polar);
    p.snr_db = f.number(-1'000.0, 1'000.0);
    p.rcs_dbsm = f.number(-1'000.0, 1'000.0);
    if (f.skipEmpty()) {
        return f.complete();  // no IFF reply
    }
    IffReply reply;
    reply.mode5Valid = f.integer(0, 1) == 1;
    if (!f.skipEmpty()) {
        reply.mode3a = static_cast<std::uint16_t>(f.integer(0, 7777));
    }
    if (!f.skipEmpty()) {
        reply.altitude_ft = f.number(-2'000.0, 200'000.0);
    }
    p.iff = reply;
    return f.complete();
}

}  // namespace

void writeRecording(std::ostream& out, const Recording& r) {
    const std::locale oldLocale = out.imbue(std::locale::classic());
    const auto oldPrecision = out.precision(std::numeric_limits<double>::max_digits10);

    out << kHeader << "\n# state,time_s,antenna_deg,mode,rotation_s,range_m";
    for (Subsystem unit : kSubsystems) {
        out << ',' << toString(unit);
    }
    out << "\n# plot,time_s,range_m,bearing_deg,snr_db,rcs_dbsm,mode5,squawk,altitude_ft\n";
    out << "start," << r.start_s << '\n';
    for (const SensorState& s : r.states) {
        out << "state," << s.time_s << ',' << s.antennaBearing_deg << ','
            << static_cast<int>(s.status.settings.mode) << ','
            << s.status.settings.rotationPeriod_s << ',' << s.status.settings.range_m;
        for (Health h : s.status.health) {
            out << ',' << static_cast<int>(h);
        }
        out << '\n';
    }
    for (const Plot& p : r.plots) {
        out << "plot," << p.time_s << ',' << p.polar.range_m << ',' << p.polar.bearing_deg << ','
            << p.snr_db << ',' << p.rcs_dbsm << ',';
        if (p.iff) {
            out << (p.iff->mode5Valid ? 1 : 0) << ',';
            if (p.iff->mode3a) {
                out << *p.iff->mode3a;
            }
            out << ',';
            if (p.iff->altitude_ft) {
                out << *p.iff->altitude_ft;
            }
        }
        out << '\n';
    }
    out << "end," << r.end_s << '\n';

    out.precision(oldPrecision);
    out.imbue(oldLocale);
}

std::optional<Recording> readRecording(std::istream& in, std::string& error) {
    Recording r;
    std::string line;
    int lineNumber = 0;
    bool started = false;
    bool ended = false;

    const auto fail = [&](const std::string& message) {
        error = message;
        return std::nullopt;
    };
    while (std::getline(in, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (lineNumber == 1) {
            if (line != kHeader) {
                return fail("This is not a radar recording of version 2.");
            }
            continue;
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }

        const std::vector<std::string> fields = split(line);
        FieldReader f(fields);
        bool ok = !ended;
        if (fields[0] == "start") {
            r.start_s = f.number(0.0, kMaxTime_s);
            ok = ok && !started && f.complete();
            started = true;
        } else if (fields[0] == "state") {
            SensorState s;
            ok = ok && started && readState(f, s) &&
                 (r.states.empty() ? s.time_s <= r.start_s : s.time_s >= r.states.back().time_s);
            r.states.push_back(s);
        } else if (fields[0] == "plot") {
            Plot p;
            ok = ok && started && readPlot(f, p) &&
                 p.time_s >= (r.plots.empty() ? r.start_s : r.plots.back().time_s);
            r.plots.push_back(std::move(p));
        } else if (fields[0] == "end") {
            r.end_s = f.number(r.start_s, kMaxTime_s);
            ok = ok && f.complete() && !r.states.empty() && r.states.back().time_s <= r.end_s &&
                 (r.plots.empty() || r.plots.back().time_s <= r.end_s);
            ended = true;
        } else {
            ok = false;
        }
        if (!ok) {
            return fail("Line " + std::to_string(lineNumber) + " is not valid.");
        }
    }
    if (lineNumber == 0) {
        return fail("The file is empty.");
    }
    if (!ended) {
        return fail("The recording is incomplete: its end is missing.");
    }
    return r;
}

// ----------------------------------------------------------------- replay

ReplaySource::ReplaySource(std::shared_ptr<const Recording> recording)
    : recording_(std::move(recording)), time_s_(recording_->start_s) {}

SweepData ReplaySource::advance(double dt_s) {
    SweepData out;
    out.startTime_s = time_s_;
    out.startBearing_deg = antennaBearing();

    time_s_ = std::min(time_s_ + dt_s, recording_->end_s);
    const auto& states = recording_->states;
    // A change at time t applies to the sweep that starts at t.
    while (state_ + 1 < states.size() && states[state_ + 1].time_s < time_s_) {
        ++state_;
    }
    const auto& plots = recording_->plots;
    while (nextPlot_ < plots.size() && plots[nextPlot_].time_s <= time_s_) {
        out.plots.push_back(plots[nextPlot_++]);
    }

    out.endTime_s = time_s_;
    out.sweep_deg = normalizeBearing(antennaBearing() - out.startBearing_deg);
    return out;
}

double ReplaySource::antennaBearing() const { return state().bearingAt(time_s_); }

}  // namespace radar
