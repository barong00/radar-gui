#include "app/LogModel.h"

#include <QBrush>

#include <algorithm>
#include <cmath>

#include "app/Format.h"
#include "app/RadarEngine.h"
#include "app/Theme.h"
#include "core/Units.h"

namespace units = radar::units;
using radar::EventType;
using radar::LogEntry;

namespace {

QString alertText(const LogEntry& e) {
    if (e.system) {
        return QString("%1 %2").arg(radar::toString(e.system->unit),
                                    QString(radar::toString(e.system->health)).toLower());
    }
    return e.alert == radar::AlertType::Emergency
               ? QString("squawk %1").arg(format::squawk(e.squawk))
               : QString("%1 inside alert range").arg(radar::toString(e.identity));
}

}  // namespace

QString logEntryText(const LogEntry& e) {
    const QString identity = radar::toString(e.identity);
    switch (e.type) {
        case EventType::Update: return e.manoeuvring ? "manoeuvring" : "";
        case EventType::TrackStarted: return "New track, " + identity;
        case EventType::TrackCoasting: return "Coasting (no detection)";
        case EventType::TrackResumed: return "Detected again";
        case EventType::TrackLost: return "Track lost";
        case EventType::IdentityChanged:
            return QString("Identity %1 (%2)").arg(identity, e.identityManual ? "operator" : "IFF");
        case EventType::SquawkChanged: return "Squawk " + format::squawk(e.squawk);
        case EventType::AlertRaised: return "ALERT: " + alertText(e);
        case EventType::AlertAcknowledged: return "Ack: " + alertText(e);
        case EventType::AlertCleared:
            return (e.system ? "Recovered: " : "Alert cleared: ") + alertText(e);
        case EventType::Classified:
            return e.targetClass
                       ? QString("Class %1 (%2 %)")
                             .arg(radar::toString(*e.targetClass))
                             .arg(std::lround(e.classConfidence * 100.0))
                       : QString();
        case EventType::RadarConfigured:
            return e.settings ? "Radar: " + format::radarSettings(*e.settings) : QString();
    }
    return {};
}

LogModel::LogModel(const RadarEngine& engine, int trackNumber, QObject* parent)
    : QAbstractTableModel(parent), engine_(engine), trackNumber_(trackNumber) {
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(kRefreshInterval_ms);
    connect(&refreshTimer_, &QTimer::timeout, this, &LogModel::refreshNow);
    connect(&engine_, &RadarEngine::updated, this, [this] {
        if (!refreshTimer_.isActive()) {
            refreshTimer_.start();
        }
    });
    // Another log: its sequence numbers start again.
    connect(&engine_, &RadarEngine::sessionChanged, this, [this] {
        beginResetModel();
        rows_ = source();
        endResetModel();
    });
    refreshNow();
}

void LogModel::setTrackNumber(int trackNumber) {
    if (trackNumber == trackNumber_) {
        return;
    }
    beginResetModel();
    trackNumber_ = trackNumber;
    rows_ = source();
    endResetModel();
}

const std::deque<LogEntry>& LogModel::source() const {
    static const std::deque<LogEntry> empty;
    if (trackNumber_ == kAllTracks) {
        return engine_.log().events();
    }
    const radar::TrackRecord* record = engine_.log().track(trackNumber_);
    return record == nullptr ? empty : record->entries;
}

void LogModel::refreshNow() {
    refreshTimer_.stop();
    const auto& entries = source();

    // Sequence numbers only grow, so rows older than the first entry are gone
    // from the log: it was full, or the scenario was restarted.
    const auto firstKept = std::find_if(rows_.begin(), rows_.end(), [&](const LogEntry& e) {
        return !entries.empty() && e.sequence >= entries.front().sequence;
    });
    if (firstKept != rows_.begin()) {
        beginRemoveRows({}, 0, static_cast<int>(firstKept - rows_.begin()) - 1);
        rows_.erase(rows_.begin(), firstKept);
        endRemoveRows();
    }

    const auto firstNew = std::find_if(entries.begin(), entries.end(), [&](const LogEntry& e) {
        return rows_.empty() || e.sequence > rows_.back().sequence;
    });
    if (firstNew != entries.end()) {
        const int added = static_cast<int>(entries.end() - firstNew);
        beginInsertRows({}, rowCount(), rowCount() + added - 1);
        rows_.insert(rows_.end(), firstNew, entries.end());
        endInsertRows();
    }
}

int LogModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

int LogModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant LogModel::headerData(int section, Qt::Orientation o, int role) const {
    if (o != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
        case Time:        return "T+";
        case TrackNo:     return "TN";
        case Bearing:     return "Brg";
        case Range:       return "Rng NM";
        case Course:      return "Crs";
        case Speed:       return "Spd kt";
        case FlightLevel: return "FL";
        case Event:       return "Event";
        default:          return {};
    }
}

QVariant LogModel::displayValue(const LogEntry& e, int column) const {
    if (e.trackNumber == 0 && column != Time && column != Event) {
        return {};  // about the radar, not a track
    }
    switch (column) {
        case Time: return format::simTime(e.time_s);
        case TrackNo: return format::trackNumber(e.trackNumber);
        case Bearing: return e.position ? format::bearing(e.position->bearing_deg) : QString();
        case Range:
            return e.position ? QString::number(units::metresToNm(e.position->range_m), 'f', 1)
                              : QString();
        case Course:
            return QString("%1").arg(static_cast<int>(std::lround(e.course_deg)) % 360, 3, 10,
                                     QChar('0'));
        case Speed: return static_cast<int>(std::lround(units::mpsToKnots(e.speed_mps)));
        case FlightLevel:
            return e.altitude_ft
                       ? QString("%1").arg(static_cast<int>(units::feetToFlightLevel(*e.altitude_ft)),
                                           3, 10, QChar('0'))
                       : QString("---");
        case Event: return logEntryText(e);
        default: return {};
    }
}

QVariant LogModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const LogEntry& e = rows_[static_cast<std::size_t>(index.row())];
    switch (role) {
        case Qt::DisplayRole: return displayValue(e, index.column());
        case Qt::ToolTipRole:  // complete text, if the column is too narrow
            return index.column() == Event ? QVariant(logEntryText(e)) : QVariant();
        case TrackNumberRole: return e.trackNumber;
        case IsAlertRole: return e.isAlert();
        case Qt::TextAlignmentRole:
            return index.column() == Event ? QVariant(Qt::AlignLeft | Qt::AlignVCenter)
                                           : QVariant(Qt::AlignRight | Qt::AlignVCenter);
        case Qt::ForegroundRole:
            // Same colours as on the scope: red emergency, orange zone violation.
            if (e.type == EventType::AlertRaised) {
                const bool red = e.alert == radar::AlertType::Emergency ||
                                 (e.system && e.system->health == radar::Health::Failed);
                return QBrush(red ? theme::kEmergency : theme::kAlertRing);
            }
            return {};
        default: return {};
    }
}
