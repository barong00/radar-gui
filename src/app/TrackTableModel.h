#pragma once

#include <QAbstractTableModel>
#include <QElapsedTimer>
#include <QTimer>

#include <cstdint>
#include <optional>
#include <vector>

#include "core/TrackClassifier.h"
#include "core/Tracker.h"

class RadarEngine;

// Tabular view of displayed tracks for the operator's track list.
//
// * Holds a lightweight snapshot (TrackRow), not full tracks, so a refresh
//   does not copy every track's position history.
// * Refreshes at most kRefreshInterval_ms: a list is read, not watched, and
//   4 Hz is plenty while saving 90 % of the work compared with 60 Hz.
// * If the set of tracks is unchanged only dataChanged() is emitted, so the
//   view keeps its selection and scroll position; a reset happens only when
//   tracks appear or disappear.
class TrackTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column { TrackNo, Ident, Class, Status, Squawk, FlightLevel, Range, Bearing, Speed, Course, ColumnCount };
    static constexpr int TrackNumberRole = Qt::UserRole + 1;
    static constexpr int SortRole = Qt::UserRole + 2;
    static constexpr qint64 kRefreshInterval_ms = 250;

    explicit TrackTableModel(const RadarEngine& engine, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

public slots:
    void refresh();         // rate-limited, connected to engine updates
    void refreshNow();      // immediate, for operator actions

private:
    struct TrackRow {
        int trackNumber;
        radar::Identity identity;
        bool identityManual;
        radar::TrackStatus status;
        std::optional<std::uint16_t> squawk;
        std::optional<double> altitude_ft;
        radar::Polar polar;  // extrapolated to display time
        double speed_mps;
        double course_deg;
        bool emergency;
        bool unacknowledgedAlert;
        std::optional<radar::Classification> classification;
    };

    QVariant displayValue(const TrackRow& r, int column) const;
    QVariant sortValue(const TrackRow& r, int column) const;

    const RadarEngine& engine_;
    std::vector<TrackRow> rows_;
    QElapsedTimer sinceRefresh_;
    QTimer trailingRefresh_;  // guarantees the last update is shown, e.g. after a freeze
};
