#pragma once

#include <QAbstractTableModel>
#include <QTimer>

#include <deque>

#include "core/EventLog.h"

class RadarEngine;

// Plain-language description of a log entry. Empty for a routine measurement.
QString logEntryText(const radar::LogEntry& entry);

// Log entries as a table, oldest first: either the events of the whole scope,
// or everything recorded about one track.
//
// Mirrors the engine's log at 4 Hz by adding and removing only the rows that
// changed, so the view keeps its scroll position while the operator reads.
class LogModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column { Time, TrackNo, Bearing, Range, Course, Speed, FlightLevel, Event, ColumnCount };
    static constexpr int TrackNumberRole = Qt::UserRole + 1;
    static constexpr int IsAlertRole = Qt::UserRole + 2;
    static constexpr int kRefreshInterval_ms = 250;
    static constexpr int kAllTracks = -1;

    // trackNumber: one track's record, or kAllTracks for the scope's events.
    LogModel(const RadarEngine& engine, int trackNumber, QObject* parent = nullptr);

    int trackNumber() const { return trackNumber_; }
    void setTrackNumber(int trackNumber);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

public slots:
    void refreshNow();

private:
    const std::deque<radar::LogEntry>& source() const;
    QVariant displayValue(const radar::LogEntry& e, int column) const;

    const RadarEngine& engine_;
    int trackNumber_;
    std::deque<radar::LogEntry> rows_;  // a copy, so rows can be compared by sequence
    QTimer refreshTimer_;  // started by the first update after a refresh
};
