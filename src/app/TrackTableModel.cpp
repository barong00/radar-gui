#include "app/TrackTableModel.h"

#include <QBrush>
#include <QFont>

#include <algorithm>
#include <cmath>

#include "app/Alerts.h"
#include "app/RadarEngine.h"
#include "app/Theme.h"
#include "core/Units.h"

namespace units = radar::units;

TrackTableModel::TrackTableModel(const RadarEngine& engine, QObject* parent)
    : QAbstractTableModel(parent), engine_(engine) {
    connect(&engine_, &RadarEngine::updated, this, &TrackTableModel::refresh);
    refresh();
}

void TrackTableModel::refresh() {
    std::vector<radar::Track> next;
    for (const auto& t : engine_.tracker().tracks()) {
        if (t.isDisplayed()) {
            next.push_back(t);
            // Present the extrapolated position, consistent with the scope.
            next.back().position = t.predict(engine_.sensor().currentTime());
        }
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

QVariant TrackTableModel::displayValue(const radar::Track& t, int column) const {
    const radar::Polar polar = t.polar();
    switch (column) {
        case TrackNo: return QString("%1").arg(t.trackNumber, 4, 10, QChar('0'));
        case Ident:
            return QString(radar::toString(t.identity)) + (t.identityManual ? " (M)" : "");
        case Status: return radar::toString(t.status);
        case Squawk:
            return t.squawk ? QString("%1").arg(*t.squawk, 4, 10, QChar('0')) : QString("----");
        case FlightLevel:
            return t.altitude_ft
                       ? QString("%1").arg(static_cast<int>(units::feetToFlightLevel(*t.altitude_ft)),
                                           3, 10, QChar('0'))
                       : QString("---");
        case Range: return QString::number(units::metresToNm(polar.range_m), 'f', 1);
        case Bearing: return QString("%1").arg(polar.bearing_deg, 5, 'f', 1, QChar('0'));
        case Speed: return static_cast<int>(std::lround(units::mpsToKnots(t.speed())));
        case Course: return QString("%1").arg(static_cast<int>(std::lround(t.heading())) % 360, 3, 10, QChar('0'));
        default: return {};
    }
}

QVariant TrackTableModel::sortValue(const radar::Track& t, int column) const {
    switch (column) {
        case TrackNo: return t.trackNumber;
        case FlightLevel: return t.altitude_ft.value_or(-1.0);
        case Range: return t.polar().range_m;
        case Bearing: return t.polar().bearing_deg;
        case Speed: return t.speed();
        case Course: return t.heading();
        default: return displayValue(t, column);
    }
}

QVariant TrackTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) {
        return {};
    }
    const radar::Track& t = rows_[static_cast<std::size_t>(index.row())];

    switch (role) {
        case Qt::DisplayRole: return displayValue(t, index.column());
        case SortRole: return sortValue(t, index.column());
        case TrackNumberRole: return t.trackNumber;
        case Qt::TextAlignmentRole:
            return index.column() == Ident || index.column() == Status
                       ? QVariant(Qt::AlignLeft | Qt::AlignVCenter)
                       : QVariant(Qt::AlignRight | Qt::AlignVCenter);
        case Qt::ForegroundRole:
            if (t.isEmergency()) {
                return QBrush(theme::kEmergency);
            }
            if (index.column() == Ident) {
                return QBrush(theme::identityColour(t.identity));
            }
            if (t.status == radar::TrackStatus::Coasting) {
                return QBrush(QColor(140, 140, 140));
            }
            return {};
        case Qt::FontRole:
            if (alerts::needsAttention(t, alertRange_m_)) {
                QFont f;
                f.setBold(true);
                return f;
            }
            return {};
        default: return {};
    }
}
