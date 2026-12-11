#include "app/TrackTableModel.h"

#include <QBrush>
#include <QFont>

#include <algorithm>
#include <cmath>

#include "app/Format.h"
#include "app/RadarEngine.h"
#include "app/Theme.h"
#include "core/Units.h"

namespace units = radar::units;

TrackTableModel::TrackTableModel(const RadarEngine& engine, QObject* parent)
    : QAbstractTableModel(parent), engine_(engine) {
    trailingRefresh_.setSingleShot(true);
    connect(&trailingRefresh_, &QTimer::timeout, this, &TrackTableModel::refreshNow);
    connect(&engine_, &RadarEngine::updated, this, &TrackTableModel::refresh);
    refreshNow();
}

void TrackTableModel::refresh() {
    const qint64 elapsed = sinceRefresh_.elapsed();
    if (elapsed < kRefreshInterval_ms) {
        // Too soon. Don't drop the update: schedule one trailing refresh so the
        // table never stays stale if updates stop (freeze, end of fast-forward).
        if (!trailingRefresh_.isActive()) {
            trailingRefresh_.start(static_cast<int>(kRefreshInterval_ms - elapsed));
        }
        return;
    }
    refreshNow();
}

void TrackTableModel::refreshNow() {
    trailingRefresh_.stop();
    sinceRefresh_.start();
    const double now = engine_.now();
    const auto& alerts = engine_.alerts();

    std::vector<TrackRow> next;
    for (const auto& t : engine_.tracker().tracks()) {
        if (!t.isDisplayed()) {
            continue;
        }
        next.push_back({t.trackNumber, t.identity, t.identityManual, t.status, t.squawk,
                        t.altitude_ft, radar::toPolar(t.predict(now)), t.speed(), t.heading(),
                        t.isEmergency(), alerts.hasUnacknowledged(t.trackNumber),
                        engine_.classification(t.trackNumber)});
    }
    std::sort(next.begin(), next.end(),
              [](const auto& a, const auto& b) { return a.trackNumber < b.trackNumber; });

    const bool sameSet =
        next.size() == rows_.size() &&
        std::equal(next.begin(), next.end(), rows_.begin(),
                   [](const auto& a, const auto& b) { return a.trackNumber == b.trackNumber; });

    if (sameSet) {
        rows_ = std::move(next);
        if (!rows_.empty()) {
            emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1));
        }
    } else {
        beginResetModel();
        rows_ = std::move(next);
        endResetModel();
    }
}

int TrackTableModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

int TrackTableModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant TrackTableModel::headerData(int section, Qt::Orientation o, int role) const {
    if (o != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
        case TrackNo:     return "TN";
        case Ident:       return "Ident";
        case Class:       return "Class";
        case Status:      return "Status";
        case Squawk:      return "SSR";
        case FlightLevel: return "FL";
        case Range:       return "Rng NM";
        case Bearing:     return "Brg";
        case Speed:       return "Spd kt";
        case Course:      return "Crs";
        default:          return {};
    }
}

QVariant TrackTableModel::displayValue(const TrackRow& r, int column) const {
    switch (column) {
        case TrackNo: return QString("%1").arg(r.trackNumber, 4, 10, QChar('0'));
        case Ident: return QString(radar::toString(r.identity)) + (r.identityManual ? " (M)" : "");
        case Class: return format::classification(r.classification, engine_.classifierAvailable());
        case Status: return radar::toString(r.status);
        case Squawk:
            return r.squawk ? QString("%1").arg(*r.squawk, 4, 10, QChar('0')) : QString("----");
        case FlightLevel:
            return r.altitude_ft
                       ? QString("%1").arg(static_cast<int>(units::feetToFlightLevel(*r.altitude_ft)),
                                           3, 10, QChar('0'))
                       : QString("---");
        case Range: return QString::number(units::metresToNm(r.polar.range_m), 'f', 1);
        case Bearing: return format::bearing(r.polar.bearing_deg);
        case Speed: return static_cast<int>(std::lround(units::mpsToKnots(r.speed_mps)));
        case Course:
            return QString("%1").arg(static_cast<int>(std::lround(r.course_deg)) % 360, 3, 10,
                                     QChar('0'));
        default: return {};
    }
}

QVariant TrackTableModel::sortValue(const TrackRow& r, int column) const {
    switch (column) {
        case TrackNo: return r.trackNumber;
        case Class:  // by class, most confident first
            return r.classification
                       ? static_cast<int>(r.classification->targetClass) * 1000 -
                             static_cast<int>(std::lround(r.classification->confidence * 100.0))
                       : 9999;
        case FlightLevel: return r.altitude_ft.value_or(-1.0);
        case Range: return r.polar.range_m;
        case Bearing: return r.polar.bearing_deg;
        case Speed: return r.speed_mps;
        case Course: return r.course_deg;
        default: return displayValue(r, column);
    }
}

QVariant TrackTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const TrackRow& r = rows_[static_cast<std::size_t>(index.row())];

    switch (role) {
        case Qt::DisplayRole: return displayValue(r, index.column());
        case SortRole: return sortValue(r, index.column());
        case TrackNumberRole: return r.trackNumber;
        case Qt::TextAlignmentRole:
            return index.column() == Ident || index.column() == Class || index.column() == Status
                       ? QVariant(Qt::AlignLeft | Qt::AlignVCenter)
                       : QVariant(Qt::AlignRight | Qt::AlignVCenter);
        case Qt::ForegroundRole:
            if (r.emergency) {
                return QBrush(theme::kEmergency);
            }
            if (index.column() == Ident) {
                return QBrush(theme::identityColour(r.identity));
            }
            if (index.column() == Class && r.classification &&
                r.classification->targetClass == radar::TargetClass::Unknown) {
                return QBrush(theme::kAlertRing);  // the operator should notice it
            }
            if (r.status == radar::TrackStatus::Coasting) {
                return QBrush(QColor(140, 140, 140));
            }
            return {};
        case Qt::ToolTipRole:
            if (index.column() == Class) {
                return r.classification ? QVariant() : QVariant("Classified after a few radar updates");
            }
            return {};
        case Qt::FontRole:
            if (r.unacknowledgedAlert) {
                QFont f;
                f.setBold(true);
                return f;
            }
            return {};
        default: return {};
    }
}
