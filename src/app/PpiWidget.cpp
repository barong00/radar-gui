#include "app/PpiWidget.h"

#include <QConicalGradient>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

#include "app/RadarEngine.h"
#include "app/Theme.h"
#include "core/Units.h"

using radar::Identity;
using radar::Track;
using radar::TrackStatus;
using radar::Vec2;
namespace units = radar::units;

namespace {

// Operator range scales in nautical miles; the scope always shows four rings.
constexpr std::array<double, 5> kRangeScalesNm{5, 10, 20, 40, 80};
constexpr int kRingCount = 4;
constexpr double kScopeMarginPx = 34.0;
constexpr double kSymbolSizePx = 8.0;
constexpr double kPickRadiusPx = 14.0;
constexpr double kLeaderSeconds = 60.0;  // velocity leader shows 1 minute ahead
constexpr double kSweepTrailDeg = 50.0;
constexpr double kAlertRingPx = kSymbolSizePx + 6.0;

unsigned bit(PpiWidget::Layer l) { return 1u << static_cast<unsigned>(l); }

QFont monospaceFont(double pointSize) {
    QFont f("Monospace");
    f.setStyleHint(QFont::TypeWriter);
    f.setPointSizeF(pointSize);
    return f;
}

// Simplified MIL-STD-2525 air-track frames: open at the bottom, shape
// encodes identity so it survives colour-blindness and monochrome displays.
void drawIdentityFrame(QPainter& p, QPointF c, Identity id, double s) {
    QPainterPath path;
    switch (id) {
        case Identity::Friend:  // half circle
            path.arcMoveTo(QRectF(c.x() - s, c.y() - s, 2 * s, 2 * s), 0);
            path.arcTo(QRectF(c.x() - s, c.y() - s, 2 * s, 2 * s), 0, 180);
            break;
        case Identity::Hostile:  // half diamond
            path.moveTo(c.x() - s, c.y() + 0.2 * s);
            path.lineTo(c.x(), c.y() - s);
            path.lineTo(c.x() + s, c.y() + 0.2 * s);
            break;
        case Identity::Neutral:  // half square
            path.moveTo(c.x() - s, c.y() + 0.3 * s);
            path.lineTo(c.x() - s, c.y() - s);
            path.lineTo(c.x() + s, c.y() - s);
            path.lineTo(c.x() + s, c.y() + 0.3 * s);
            break;
        case Identity::Unknown: {  // half quatrefoil
            const double r = 0.48 * s;
            path.arcMoveTo(QRectF(c.x() - s, c.y() - r, 2 * r, 2 * r), 225);
            path.arcTo(QRectF(c.x() - s, c.y() - r, 2 * r, 2 * r), 225, -135);
            path.arcTo(QRectF(c.x() - r, c.y() - s, 2 * r, 2 * r), 180, -180);
            path.arcTo(QRectF(c.x() + s - 2 * r, c.y() - r, 2 * r, 2 * r), 90, -135);
            break;
        }
    }
    p.drawPath(path);
}

}  // namespace

PpiWidget::PpiWidget(const RadarEngine& engine, QWidget* parent)
    : QWidget(parent),
      engine_(engine),
      labelFont_(monospaceFont(8.0)),
      overlayFont_(monospaceFont(9.0)),
      displayRange_m_(units::nmToMetres(kRangeScalesNm.back())),
      layers_(bit(Layer::RawPlots) | bit(Layer::Trails) | bit(Layer::Labels) |
              bit(Layer::VelocityLeaders) | bit(Layer::AlertRing)) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(400, 400);
    updateProjection();
    connect(&engine_, &RadarEngine::updated, this, qOverload<>(&QWidget::update));
}

// ---------------------------------------------------------------- settings

bool PpiWidget::isLayerVisible(Layer l) const { return (layers_ & bit(l)) != 0; }

void PpiWidget::setLayerVisible(Layer layer, bool visible) {
    layers_ = visible ? (layers_ | bit(layer)) : (layers_ & ~bit(layer));
    update();
}

void PpiWidget::setDisplayRange(double metres) {
    if (std::abs(metres - displayRange_m_) < 1.0) {
        return;
    }
    displayRange_m_ = metres;
    updateProjection();
    emit displayRangeChanged(metres);
    update();
}

void PpiWidget::zoomIn() {
    const double nm = units::metresToNm(displayRange_m_);
    for (auto it = kRangeScalesNm.rbegin(); it != kRangeScalesNm.rend(); ++it) {
        if (*it < nm - 0.01) {
            setDisplayRange(units::nmToMetres(*it));
            return;
        }
    }
}

void PpiWidget::zoomOut() {
    const double nm = units::metresToNm(displayRange_m_);
    for (double scale : kRangeScalesNm) {
        if (scale > nm + 0.01) {
            setDisplayRange(units::nmToMetres(scale));
            return;
        }
    }
}

void PpiWidget::setSelectedTrack(int trackNumber) {
    if (trackNumber == selectedTrack_) {
        return;
    }
    selectedTrack_ = trackNumber;
    emit trackSelected(trackNumber);
    update();
}

// ------------------------------------------------------------ static layer

void PpiWidget::resizeEvent(QResizeEvent* event) {
    updateProjection();
    QWidget::resizeEvent(event);
}

void PpiWidget::updateProjection() {
    projection_ = ScopeProjection(QSizeF(size()), displayRange_m_, kScopeMarginPx);
    staticLayer_ = QPixmap();  // rebuilt lazily on the next paint
}

void PpiWidget::rebuildStaticLayer() {
    const qreal dpr = devicePixelRatioF();
    staticLayer_ = QPixmap(size() * dpr);
    staticLayer_.setDevicePixelRatio(dpr);
    staticLayer_.fill(theme::kBackground);

    QPainter p(&staticLayer_);
    p.setRenderHint(QPainter::Antialiasing);
    drawScopeFace(p);
    drawRangeRings(p);
    drawBearingScale(p);
}

void PpiWidget::drawScopeFace(QPainter& p) const {
    p.setPen(QPen(theme::kGrid, 1.5));
    p.setBrush(theme::kScopeFill);
    p.drawEllipse(projection_.centre(), projection_.radiusPx(), projection_.radiusPx());
    p.setBrush(Qt::NoBrush);
}

void PpiWidget::drawRangeRings(QPainter& p) const {
    const QPointF c = projection_.centre();
    const double R = projection_.radiusPx();
    const double ringNm = units::metresToNm(displayRange_m_) / kRingCount;

    QFont f = font();
    f.setPointSizeF(8.0);
    p.setFont(f);

    for (int i = 1; i <= kRingCount; ++i) {
        const double r = R * i / kRingCount;
        p.setPen(QPen(theme::kGrid, 1.0, i == kRingCount ? Qt::SolidLine : Qt::DotLine));
        p.drawEllipse(c, r, r);
        // Ring label on the 045 radial, out of the way of the cardinal lines.
        p.setPen(theme::kGridText);
        p.drawText(c + ScopeProjection::direction(45.0) * r + QPointF(3, -3),
                   QString::number(ringNm * i, 'g', 3));
    }

    p.setPen(QPen(theme::kGrid, 1.0, Qt::DotLine));
    for (int b = 0; b < 360; b += 30) {
        p.drawLine(c, c + ScopeProjection::direction(b) * R);
    }
}

void PpiWidget::drawBearingScale(QPainter& p) const {
    const QPointF c = projection_.centre();
    const double R = projection_.radiusPx();
    QFont f = font();
    f.setPointSizeF(8.5);
    p.setFont(f);
    const QFontMetricsF fm(f);

    for (int b = 0; b < 360; b += 5) {
        const QPointF dir = ScopeProjection::direction(b);
        const double len = (b % 30 == 0) ? 10.0 : (b % 10 == 0 ? 6.0 : 3.0);
        p.setPen(QPen(theme::kGrid, b % 30 == 0 ? 1.5 : 1.0));
        p.drawLine(c + dir * R, c + dir * (R + len));
        if (b % 30 == 0) {
            const QString label = QString("%1").arg(b, 3, 10, QChar('0'));
            const QPointF at = c + dir * (R + 21);
            const QSizeF sz = fm.size(Qt::TextSingleLine, label);
            p.setPen(theme::kGridText);
            p.drawText(QRectF(at.x() - sz.width() / 2, at.y() - sz.height() / 2, sz.width(),
                              sz.height()),
                       Qt::AlignCenter, label);
        }
    }
}

// ----------------------------------------------------------- dynamic layer

void PpiWidget::paintEvent(QPaintEvent* /*event*/) {
    if (staticLayer_.isNull()) {
        rebuildStaticLayer();
    }
    QPainter p(this);
    p.drawPixmap(0, 0, staticLayer_);
    p.setRenderHint(QPainter::Antialiasing);

    p.save();
    QPainterPath clip;
    clip.addEllipse(projection_.centre(), projection_.radiusPx(), projection_.radiusPx());
    p.setClipPath(clip);
    drawSweep(p);
    if (isLayerVisible(Layer::AlertRing)) {
        drawAlertRing(p);
    }
    if (isLayerVisible(Layer::RawPlots)) {
        drawPlots(p);
    }
    drawTracks(p);
    if (isLayerVisible(Layer::GroundTruth)) {
        drawTruth(p);  // on top, so tracker error is visible against the symbols
    }
    p.restore();

    drawOverlay(p);
}

void PpiWidget::drawAlertRing(QPainter& p) const {
    const double r = engine_.alerts().zoneRange() * projection_.pixelsPerMetre();
    p.setPen(QPen(theme::kAlertRing, 1.2, Qt::DashLine));
    p.drawEllipse(projection_.centre(), r, r);
}

void PpiWidget::drawSweep(QPainter& p) const {
    const double az = engine_.sensor().antennaBearing();
    const QPointF c = projection_.centre();
    const double R = projection_.radiusPx();

    // QConicalGradient angles are counter-clockwise from 3 o'clock; compass
    // bearings are clockwise from north. The fading trail lies behind the
    // (clockwise-moving) beam, i.e. counter-clockwise of it.
    QConicalGradient g(c, 90.0 - az);
    QColor bright = theme::kSweep;
    bright.setAlpha(90);
    QColor clear = theme::kSweep;
    clear.setAlpha(0);
    g.setColorAt(0.0, bright);
    g.setColorAt(kSweepTrailDeg / 360.0, clear);
    g.setColorAt(1.0, clear);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, R, R);
    p.setBrush(Qt::NoBrush);

    p.setPen(QPen(theme::kSweep, 1.5));
    p.drawLine(c, c + ScopeProjection::direction(az) * R);
}

void PpiWidget::drawPlots(QPainter& p) const {
    const double now = engine_.now();
    const double persistence =
        RadarEngine::kPlotPersistenceScans * engine_.sensor().info().rotationPeriod_s;
    p.setPen(Qt::NoPen);
    for (const auto& plot : engine_.recentPlots()) {
        const double age = std::clamp((now - plot.time_s) / persistence, 0.0, 1.0);
        QColor col = theme::kPlot;
        col.setAlphaF(static_cast<float>(1.0 - age) * 0.9f);
        p.setBrush(col);
        p.drawEllipse(projection_.toScreen(plot.position), 2.2, 2.2);
    }
    p.setBrush(Qt::NoBrush);
}

void PpiWidget::drawTruth(QPainter& p) const {
    p.setPen(QPen(theme::kTruth, 1.4));
    for (const auto& t : engine_.sensor().groundTruth()) {
        const QPointF s = projection_.toScreen(t.position);
        p.drawLine(s + QPointF(-5, -5), s + QPointF(5, 5));
        p.drawLine(s + QPointF(-5, 5), s + QPointF(5, -5));
    }
}

void PpiWidget::drawTracks(QPainter& p) const {
    // Selected track last so it is drawn on top of any overlap.
    const Track* selected = nullptr;
    for (const auto& t : engine_.tracker().tracks()) {
        if (!t.isDisplayed()) {
            continue;
        }
        if (t.trackNumber == selectedTrack_) {
            selected = &t;
            continue;
        }
        drawTrack(p, t);
    }
    if (selected) {
        drawTrack(p, *selected);
    }
}

bool PpiWidget::blinkPhaseOn() const {
    return (QDateTime::currentMSecsSinceEpoch() / 500) % 2 == 0;  // 1 Hz
}

void PpiWidget::drawTrack(QPainter& p, const Track& t) const {
    const QColor colour = theme::identityColour(t.identity);
    // Extrapolate to "now" so symbols glide smoothly between scan updates
    // instead of jumping once per antenna revolution.
    const Vec2 now = t.predict(engine_.now());
    const QPointF pos = projection_.toScreen(now);

    if (isLayerVisible(Layer::Trails)) {
        p.setPen(Qt::NoPen);
        const auto n = static_cast<double>(t.history.size());
        double i = 0;
        for (const Vec2& h : t.history) {
            QColor c = colour;
            c.setAlphaF(static_cast<float>(0.15 + 0.5 * (++i / n)));
            p.setBrush(c);
            p.drawEllipse(projection_.toScreen(h), 1.3, 1.3);
        }
        p.setBrush(Qt::NoBrush);
    }

    const bool coasting = t.status == TrackStatus::Coasting;
    if (isLayerVisible(Layer::VelocityLeaders)) {
        p.setPen(QPen(colour, 1.6, coasting ? Qt::DashLine : Qt::SolidLine));
        p.drawLine(pos, projection_.toScreen(now + t.velocity * kLeaderSeconds));
    }

    p.setPen(QPen(colour, 1.8, coasting ? Qt::DotLine : Qt::SolidLine));
    drawIdentityFrame(p, pos, t.identity, kSymbolSizePx);
    p.setPen(Qt::NoPen);
    p.setBrush(colour);
    p.drawEllipse(pos, 1.8, 1.8);
    p.setBrush(Qt::NoBrush);

    // Alert ring: red for emergencies, orange for zone violations.
    // Unacknowledged alerts pulse; acknowledged ones stay as a thin steady ring.
    const auto& alerts = engine_.alerts();
    if (alerts.hasAlert(t.trackNumber)) {
        const QColor ringColour = t.isEmergency() ? theme::kEmergency : theme::kAlertRing;
        const bool pulse = alerts.hasUnacknowledged(t.trackNumber) && blinkPhaseOn();
        p.setPen(QPen(ringColour, pulse ? 3.0 : 1.2,
                      t.isEmergency() ? Qt::SolidLine : Qt::DashLine));
        p.drawEllipse(pos, kAlertRingPx, kAlertRingPx);
    }

    if (t.trackNumber == selectedTrack_) {
        p.setPen(QPen(theme::kSelection, 1.2));
        const double s = kSymbolSizePx + 9;
        p.drawRect(QRectF(pos.x() - s, pos.y() - s, 2 * s, 2 * s));
    }

    if (isLayerVisible(Layer::Labels)) {
        p.setFont(labelFont_);
        const QString fl =
            t.altitude_ft ? QString("%1").arg(static_cast<int>(units::feetToFlightLevel(*t.altitude_ft)),
                                              3, 10, QChar('0'))
                          : QString("---");
        const QString line1 = QString("%1%2")
                                  .arg(t.trackNumber, 4, 10, QChar('0'))
                                  .arg(t.isEmergency() ? " EMRG" : "");
        const QString line2 =
            QString("%1 %2").arg(fl).arg(std::lround(units::mpsToKnots(t.speed())));
        const QString line3 =
            t.squawk ? QString("A%1").arg(*t.squawk, 4, 10, QChar('0')) : QString();

        p.setPen(t.isEmergency() ? theme::kEmergency : colour);
        const QPointF origin = pos + QPointF(kSymbolSizePx + 5, -kSymbolSizePx - 4);
        p.drawText(origin, line1);
        p.drawText(origin + QPointF(0, 11), line2);
        if (!line3.isEmpty()) {
            p.drawText(origin + QPointF(0, 22), line3);
        }
    }
}

void PpiWidget::drawOverlay(QPainter& p) const {
    p.setFont(overlayFont_);
    p.setPen(theme::kOverlayText);

    const int simSeconds = static_cast<int>(engine_.now());
    const QString time = QString("%1:%2:%3")
                             .arg(simSeconds / 3600, 2, 10, QChar('0'))
                             .arg((simSeconds / 60) % 60, 2, 10, QChar('0'))
                             .arg(simSeconds % 60, 2, 10, QChar('0'));
    const double rangeNm = units::metresToNm(displayRange_m_);
    const QStringList lines{
        QString("RANGE %1 NM").arg(rangeNm, 0, 'f', 0),
        QString("RINGS %1 NM").arg(rangeNm / kRingCount, 0, 'g', 3),
        QString("ANT   %1").arg(engine_.sensor().antennaBearing(), 5, 'f', 1, QChar('0')),
        QString("T+    %1").arg(time),
    };
    double y = 18;
    for (const auto& line : lines) {
        p.drawText(QPointF(10, y), line);
        y += 14;
    }
    if (engine_.isPaused()) {
        p.setPen(theme::kAlertRing);
        p.drawText(QPointF(10, y + 6), "FROZEN");
    }
}

// --------------------------------------------------------------- interaction

int PpiWidget::trackAt(QPointF pos) const {
    int best = 0;
    double bestDist = kPickRadiusPx;
    for (const auto& t : engine_.tracker().tracks()) {
        if (!t.isDisplayed()) {
            continue;
        }
        const QPointF d = projection_.toScreen(t.predict(engine_.now())) - pos;
        const double dist = std::hypot(d.x(), d.y());
        if (dist < bestDist) {
            bestDist = dist;
            best = t.trackNumber;
        }
    }
    return best;
}

void PpiWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        setSelectedTrack(trackAt(event->position()));
    }
    QWidget::mousePressEvent(event);
}

void PpiWidget::mouseMoveEvent(QMouseEvent* event) {
    const radar::Polar polar = radar::toPolar(projection_.toWorld(event->position()));
    emit cursorMoved(polar.range_m, polar.bearing_deg, polar.range_m <= displayRange_m_);
    QWidget::mouseMoveEvent(event);
}

void PpiWidget::leaveEvent(QEvent* event) {
    emit cursorMoved(0.0, 0.0, false);
    QWidget::leaveEvent(event);
}

void PpiWidget::wheelEvent(QWheelEvent* event) {
    if (event->angleDelta().y() > 0) {
        zoomIn();
    } else if (event->angleDelta().y() < 0) {
        zoomOut();
    }
    event->accept();
}

void PpiWidget::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
        case Qt::Key_Plus:
        case Qt::Key_Equal: zoomIn(); break;
        case Qt::Key_Minus: zoomOut(); break;
        case Qt::Key_Escape: setSelectedTrack(0); break;
        default: QWidget::keyPressEvent(event); return;
    }
    event->accept();
}

void PpiWidget::contextMenuEvent(QContextMenuEvent* event) {
    const int tn = trackAt(event->pos());
    if (tn == 0) {
        return;
    }
    setSelectedTrack(tn);

    QMenu menu(this);
    menu.addSection(QString("Track %1").arg(tn, 4, 10, QChar('0')));
    if (engine_.alerts().hasUnacknowledged(tn)) {
        QAction* ack = menu.addAction("Acknowledge alert");
        connect(ack, &QAction::triggered, this, [this, tn] { emit alertAcknowledgeRequested(tn); });
        menu.addSeparator();
    }

    QAction* automatic = menu.addAction("Identity: automatic (from IFF)");
    connect(automatic, &QAction::triggered, this, [this, tn] { emit identityResetRequested(tn); });
    for (Identity id : {Identity::Friend, Identity::Neutral, Identity::Unknown, Identity::Hostile}) {
        QAction* a = menu.addAction(QString("Identity: %1").arg(radar::toString(id)));
        connect(a, &QAction::triggered, this,
                [this, tn, id] { emit identityChangeRequested(tn, id); });
    }
    menu.exec(event->globalPos());
}
