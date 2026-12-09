#pragma once

#include <QWidget>

#include "core/Geometry.h"
#include "core/Tracker.h"

class RadarEngine;
class QPainter;

// Plan Position Indicator: the classic north-up circular radar scope.
//
// Pure view: reads state from RadarEngine and reports operator intent
// (selection, identity changes, zoom) through signals. It never mutates the
// engine itself.
class PpiWidget : public QWidget {
    Q_OBJECT

public:
    enum class Layer { RawPlots, Trails, Labels, VelocityLeaders, GroundTruth, AlertRing };

    explicit PpiWidget(const RadarEngine& engine, QWidget* parent = nullptr);

    double displayRange() const { return displayRange_m_; }
    int selectedTrack() const { return selectedTrack_; }
    double alertRange() const { return alertRange_m_; }
    bool isLayerVisible(Layer l) const;

    QSize sizeHint() const override { return {900, 900}; }

public slots:
    void setDisplayRange(double metres);
    void zoomIn();
    void zoomOut();
    void setSelectedTrack(int trackNumber);  // 0 clears the selection
    void setLayerVisible(PpiWidget::Layer layer, bool visible);
    void setAlertRange(double metres);

signals:
    void trackSelected(int trackNumber);
    void cursorMoved(double range_m, double bearing_deg, bool insideScope);
    void identityChangeRequested(int trackNumber, int identityOrAuto);
    void displayRangeChanged(double metres);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // World (metres, east/north) <-> widget pixel transforms.
    QPointF centre() const;
    double scopeRadiusPx() const;
    double pixelsPerMetre() const;
    QPointF toScreen(radar::Vec2 world) const;
    radar::Vec2 toWorld(QPointF screen) const;

    void drawScope(QPainter& p) const;
    void drawRangeRings(QPainter& p) const;
    void drawBearingScale(QPainter& p) const;
    void drawAlertRing(QPainter& p) const;
    void drawSweep(QPainter& p) const;
    void drawPlots(QPainter& p) const;
    void drawTruth(QPainter& p) const;
    void drawTracks(QPainter& p) const;
    void drawTrack(QPainter& p, const radar::Track& t) const;
    void drawOverlay(QPainter& p) const;

    // Track number under the given widget position, or 0.
    int trackAt(QPointF pos) const;

    const RadarEngine& engine_;
    double displayRange_m_;
    double alertRange_m_;
    int selectedTrack_{0};
    unsigned layers_;
};
