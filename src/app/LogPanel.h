#pragma once

#include <QTabWidget>

class LogModel;
class QLabel;
class RadarEngine;

// Two log pages: the events of the whole scope, and the record of the one
// track the operator follows. Read-only, like every other view.
//
// The followed track stays on its page after it is lost or deselected, until
// another one is followed.
class LogPanel : public QTabWidget {
    Q_OBJECT

public:
    explicit LogPanel(const RadarEngine& engine, QWidget* parent = nullptr);

    int followedTrack() const;

public slots:
    void followTrack(int trackNumber);  // also brings the track page to the front
    void reset();                       // follow nothing, back to the event page

signals:
    void trackActivated(int trackNumber);  // double-click on an event

private:
    QWidget* buildEventPage();
    QWidget* buildTrackPage();
    void updateSummary();

    const RadarEngine& engine_;
    LogModel* events_{nullptr};
    LogModel* track_{nullptr};
    QLabel* summary_{nullptr};
    int trackPage_{0};
};
