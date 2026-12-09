#pragma once

#include <QAbstractTableModel>

#include <vector>

#include "core/Tracker.h"

class RadarEngine;

// Tabular view of displayed tracks for the operator's track list.
//
// Refreshes cheaply on every engine update: if the set of tracks is
// unchanged only dataChanged() is emitted, so the view keeps its selection
// and scroll position; a full reset happens only when tracks appear or go.
class TrackTableModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column { TrackNo, Ident, Status, Squawk, FlightLevel, Range, Bearing, Speed, Course, ColumnCount };
    static constexpr int TrackNumberRole = Qt::UserRole + 1;
    static constexpr int SortRole = Qt::UserRole + 2;

    explicit TrackTableModel(const RadarEngine& engine, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

    void setAlertRange(double metres) { alertRange_m_ = metres; }

public slots:
    void refresh();

private:
    QVariant displayValue(const radar::Track& t, int column) const;
    QVariant sortValue(const radar::Track& t, int column) const;

    const RadarEngine& engine_;
    std::vector<radar::Track> rows_;  // snapshot: views must not see a half-updated tracker
    double alertRange_m_{0.0};
};
