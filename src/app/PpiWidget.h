#pragma once

#include <QFont>
#include <QPixmap>
#include <QTimer>
#include <QStringList>
#include <QWidget>

#include "app/LabelLayout.h"
#include "app/ScopeProjection.h"
#include "core/Tracker.h"

class RadarEngine;
class QPainter;

// Plan Position Indicator: the classic north-up circular radar scope.
//
// Pure view: reads state from RadarEngine and reports operator intent
// (selection, identity, acknowledgement, zoom) through signals. It never
// mutates the engine itself.
//
// Rendering is split in two layers:
//   * static  - scope face, range rings, bearing scale. Drawn once into a
//               cached pixmap; rebuilt only on resize or range change.
//   * dynamic - sweep, plots, tracks, overlays. Drawn every frame.
class PpiWidget : public QWidget {
    Q_OBJECT

public:
    enum class Layer { RawPlots, Trails, Labels, VelocityLeaders, GroundTruth, AlertRing };

    explicit PpiWidget(const RadarEngine& engine, QWidget* parent = nullptr);

    double displayRange() const { return displayRange_m_; }
    int selectedTrack() const { return selectedTrack_; }
    bool isLayerVisible(Layer l) const;

    QSize sizeHint() const override { return {900, 900}; }

public slots:
    void setDisplayRange(double metres);
    void zoomIn();
    void zoomOut();
    void setSelectedTrack(int trackNumber);  // 0 clears the selection
    void setLayerVisible(PpiWidget::Layer layer, bool visible);

signals:
    void trackSelected(int trackNumber);
    void cursorMoved(double range_m, double bearing_deg, bool insideScope);
    void identityChangeRequested(int trackNumber, radar::Identity identity);
    void identityResetRequested(int trackNumber);
    void alertAcknowledgeRequested(int trackNumber);
    void displayRangeChanged(double metres);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void updateProjection();
    void rebuildStaticLayer();

    // Static layer.
    void drawScopeFace(QPainter& p) const;
    void drawRangeRings(QPainter& p) const;
    void drawBearingScale(QPainter& p) const;

    // Dynamic layer.
    void drawCoverage(QPainter& p) const;
    void drawAlertRing(QPainter& p) const;
    void drawSweep(QPainter& p) const;
    void drawPlots(QPainter& p) const;
    void drawTruth(QPainter& p) const;
    void drawTracks(QPainter& p) const;
    void drawTrack(QPainter& p, const radar::Track& t) const;
    void drawLabels(QPainter& p);  // not const: remembers label positions
    void drawOverlay(QPainter& p) const;
    void drawRadarStatus(QPainter& p) const;

    // Track number under the given widget position, or 0.
    int trackAt(QPointF pos) const;

    const RadarEngine& engine_;
    ScopeProjection projection_;
    LabelLayout labelLayout_;
    QPixmap staticLayer_;
    QTimer blinkTimer_;  // independent of the engine, so alerts pulse while frozen
    bool blinkOn_{true};
    QFont labelFont_;
    QFont overlayFont_;
    QFont classFont_;
    double displayRange_m_;
    int selectedTrack_{0};
    unsigned layers_;
};
