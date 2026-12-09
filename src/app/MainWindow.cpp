#include "app/MainWindow.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QDockWidget>
#include <QHeaderView>
#include <QLabel>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTableView>
#include <QToolBar>
#include <QVBoxLayout>

#include <cmath>

#include "app/PpiWidget.h"
#include "app/RadarEngine.h"
#include "app/Theme.h"
#include "app/TrackTableModel.h"
#include "core/AlertMonitor.h"
#include "core/Simulator.h"
#include "core/Units.h"

namespace units = radar::units;
using Layer = PpiWidget::Layer;

namespace {

RadarEngine::SensorFactory simulatorFactory(std::uint32_t seed) {
    return [seed] {
        return std::make_unique<radar::Simulator>(radar::RadarParams{}, radar::defaultScenario(),
                                                  seed);
    };
}

QString trackNumberText(int tn) { return QString("%1").arg(tn, 4, 10, QChar('0')); }

}  // namespace

MainWindow::MainWindow(std::uint32_t seed, QWidget* parent) : QMainWindow(parent), seed_(seed) {
    setWindowTitle("Radar GUI — Air Surveillance Display");

    engine_ = new RadarEngine(simulatorFactory(seed_), this);
    ppi_ = new PpiWidget(*engine_, this);
    setCentralWidget(ppi_);

    buildToolBar();
    buildTrackDock();
    buildStatusBar();

    connect(engine_, &RadarEngine::updated, this, &MainWindow::onEngineUpdated);
    connect(ppi_, &PpiWidget::trackSelected, this, &MainWindow::onScopeSelection);
    connect(ppi_, &PpiWidget::cursorMoved, this, &MainWindow::onCursorMoved);
    // Operator actions go to the engine (the only place state changes), then
    // the list is refreshed at once instead of waiting for its next 4 Hz tick.
    connect(ppi_, &PpiWidget::identityChangeRequested, this, [this](int tn, radar::Identity id) {
        engine_->setManualIdentity(tn, id);
        model_->refreshNow();
    });
    connect(ppi_, &PpiWidget::identityResetRequested, this, [this](int tn) {
        engine_->clearManualIdentity(tn);
        model_->refreshNow();
    });
    connect(ppi_, &PpiWidget::alertAcknowledgeRequested, this, [this](int tn) {
        engine_->acknowledgeAlert(tn);
        model_->refreshNow();
    });

    QSettings settings;
    restoreGeometry(settings.value("window/geometry").toByteArray());
    restoreState(settings.value("window/state").toByteArray());
}

MainWindow::~MainWindow() = default;

void MainWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("window/geometry", saveGeometry());
    settings.setValue("window/state", saveState());
    QMainWindow::closeEvent(event);
}

// --------------------------------------------------------------- layout

void MainWindow::buildToolBar() {
    QToolBar* tb = addToolBar("Controls");
    tb->setObjectName("controls");
    tb->setMovable(false);

    QAction* freeze = tb->addAction("Freeze");
    freeze->setCheckable(true);
    freeze->setShortcut(Qt::Key_Space);
    freeze->setToolTip("Freeze / resume the picture (Space)");
    connect(freeze, &QAction::toggled, engine_, &RadarEngine::setPaused);

    auto* speed = new QComboBox(tb);
    for (int s : {1, 2, 4, 8}) {
        speed->addItem(QString("x%1").arg(s), s);
    }
    speed->setToolTip("Simulation speed");
    connect(speed, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this, speed](int i) { engine_->setTimeScale(speed->itemData(i).toDouble()); });
    tb->addWidget(new QLabel(" Speed ", tb));
    tb->addWidget(speed);

    rangeCombo_ = new QComboBox(tb);
    for (int nm : {5, 10, 20, 40, 80}) {
        rangeCombo_->addItem(QString("%1 NM").arg(nm), units::nmToMetres(nm));
    }
    rangeCombo_->setCurrentIndex(rangeCombo_->count() - 1);
    rangeCombo_->setToolTip("Display range (mouse wheel or +/- on the scope)");
    connect(rangeCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int i) { ppi_->setDisplayRange(rangeCombo_->itemData(i).toDouble()); });
    connect(ppi_, &PpiWidget::displayRangeChanged, this, [this](double m) {
        const int i = rangeCombo_->findData(m);
        if (i >= 0) {
            rangeCombo_->setCurrentIndex(i);
        }
    });
    tb->addWidget(new QLabel("  Range ", tb));
    tb->addWidget(rangeCombo_);

    auto* alertNm = new QSpinBox(tb);
    alertNm->setRange(2, 80);
    alertNm->setSuffix(" NM");
    alertNm->setValue(
        static_cast<int>(std::lround(units::metresToNm(engine_->alerts().zoneRange()))));
    alertNm->setToolTip("Unknown or hostile tracks inside this range raise an alert");
    connect(alertNm, qOverload<int>(&QSpinBox::valueChanged), this,
            [this](int nm) { engine_->setAlertRange(units::nmToMetres(nm)); });
    tb->addWidget(new QLabel("  Alert ", tb));
    tb->addWidget(alertNm);

    QAction* ackAll = tb->addAction("Ack all");
    ackAll->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_K));
    ackAll->setToolTip("Acknowledge all alerts (Ctrl+K). Acknowledged alerts stop pulsing "
                       "but stay listed until the condition clears.");
    connect(ackAll, &QAction::triggered, this, [this] {
        engine_->acknowledgeAllAlerts();
        model_->refreshNow();
    });

    tb->addSeparator();
    const struct {
        const char* name;
        Layer layer;
        const char* tip;
    } layers[] = {
        {"Plots", Layer::RawPlots, "Raw primary plots with one-scan afterglow"},
        {"Trails", Layer::Trails, "Past track positions"},
        {"Leaders", Layer::VelocityLeaders, "Predicted position in 60 s"},
        {"Labels", Layer::Labels, "Track number, flight level, speed, squawk"},
        {"Alert ring", Layer::AlertRing, "Show the alert range"},
        {"Truth", Layer::GroundTruth, "Simulator ground truth (debug / evaluation)"},
    };
    for (const auto& l : layers) {
        QAction* a = tb->addAction(l.name);
        a->setCheckable(true);
        a->setChecked(ppi_->isLayerVisible(l.layer));
        a->setToolTip(l.tip);
        const Layer layer = l.layer;
        connect(a, &QAction::toggled, this,
                [this, layer](bool on) { ppi_->setLayerVisible(layer, on); });
    }

    tb->addSeparator();
    QAction* restart = tb->addAction("Restart");
    restart->setToolTip("Restart the scenario with the same seed");
    connect(restart, &QAction::triggered, this, &MainWindow::restartScenario);
}

void MainWindow::buildTrackDock() {
    model_ = new TrackTableModel(*engine_, this);
    proxy_ = new QSortFilterProxyModel(this);
    proxy_->setSourceModel(model_);
    proxy_->setSortRole(TrackTableModel::SortRole);
    proxy_->setDynamicSortFilter(true);

    table_ = new QTableView(this);
    table_->setModel(proxy_);
    table_->setSortingEnabled(true);
    table_->sortByColumn(TrackTableModel::Range, Qt::AscendingOrder);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(20);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setAlternatingRowColors(true);

    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &MainWindow::onTableSelection);
    // A model reset drops the view's selection; put it back by track number.
    connect(model_, &QAbstractItemModel::modelReset, this,
            [this] { selectRowForTrack(ppi_->selectedTrack()); });

    details_ = new QLabel(this);
    details_->setTextFormat(Qt::RichText);
    details_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    details_->setMargin(8);
    details_->setMinimumHeight(150);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(table_);
    splitter->addWidget(details_);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    auto* dock = new QDockWidget("Tracks", this);
    dock->setObjectName("tracksDock");
    dock->setWidget(splitter);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::RightDockWidgetArea, dock);
    resizeDocks({dock}, {560}, Qt::Horizontal);
}

void MainWindow::buildStatusBar() {
    alertLabel_ = new QLabel(this);
    alertLabel_->setTextFormat(Qt::RichText);
    alertLabel_->setStyleSheet(
        QString("color: %1; font-weight: bold;").arg(theme::kEmergency.name()));
    cursorLabel_ = new QLabel(this);
    cursorLabel_->setMinimumWidth(200);
    statsLabel_ = new QLabel(this);
    statusBar()->addWidget(alertLabel_, 1);
    statusBar()->addPermanentWidget(cursorLabel_);
    statusBar()->addPermanentWidget(statsLabel_);
}

// ------------------------------------------------------------ behaviour

void MainWindow::onEngineUpdated() {
    // The selected track may have been dropped by the tracker.
    if (ppi_->selectedTrack() != 0 &&
        engine_->tracker().findByTrackNumber(ppi_->selectedTrack()) == nullptr) {
        ppi_->setSelectedTrack(0);
    }
    updateDetails();
    updateAlerts();

    int shown = 0;
    for (const auto& t : engine_->tracker().tracks()) {
        shown += t.isDisplayed() ? 1 : 0;
    }
    statsLabel_->setText(QString("  Tracks %1   Seed %2   x%3 ")
                             .arg(shown)
                             .arg(seed_)
                             .arg(engine_->timeScale()));
}

void MainWindow::onScopeSelection(int trackNumber) {
    selectRowForTrack(trackNumber);
    updateDetails();
}

void MainWindow::onTableSelection() {
    if (syncingSelection_) {
        return;
    }
    const QModelIndexList rows = table_->selectionModel()->selectedRows();
    const int tn = rows.isEmpty() ? 0 : rows.first().data(TrackTableModel::TrackNumberRole).toInt();
    ppi_->setSelectedTrack(tn);
}

void MainWindow::selectRowForTrack(int trackNumber) {
    syncingSelection_ = true;
    table_->clearSelection();
    for (int r = 0; r < proxy_->rowCount(); ++r) {
        const QModelIndex idx = proxy_->index(r, 0);
        if (idx.data(TrackTableModel::TrackNumberRole).toInt() == trackNumber) {
            table_->selectRow(r);
            table_->scrollTo(idx);
            break;
        }
    }
    syncingSelection_ = false;
}

void MainWindow::onCursorMoved(double range_m, double bearing_deg, bool inside) {
    cursorLabel_->setText(inside ? QString("  Cursor %1° / %2 NM ")
                                       .arg(bearing_deg, 5, 'f', 1, QChar('0'))
                                       .arg(units::metresToNm(range_m), 0, 'f', 1)
                                 : QString());
}

void MainWindow::restartScenario() {
    ppi_->setSelectedTrack(0);
    engine_->restart(simulatorFactory(seed_));
}

void MainWindow::updateDetails() {
    const radar::Track* t = engine_->tracker().findByTrackNumber(ppi_->selectedTrack());
    if (t == nullptr) {
        details_->setText("<i>Select a track on the scope or in the list.<br>"
                          "Right-click a track to set its identity.</i>");
        return;
    }
    const radar::Polar polar =
        radar::toPolar(t->predict(engine_->sensor().currentTime()));
    const QString fl = t->altitude_ft
                           ? QString("FL%1 (Mode C)").arg(static_cast<int>(units::feetToFlightLevel(*t->altitude_ft)), 3, 10, QChar('0'))
                           : QString("unknown (no Mode C)");
    const QString ssr = t->squawk ? QString("%1").arg(*t->squawk, 4, 10, QChar('0')) : QString("none");
    const QString row = "<tr><td style='padding-right:12px;color:#8fb'>%1</td><td>%2</td></tr>";

    QString html = QString("<b style='font-size:13pt;color:%1'>Track %2</b>")
                       .arg(theme::identityColour(t->identity).name(), trackNumberText(t->trackNumber));
    if (t->isEmergency()) {
        html += QString(" <b style='color:%1'>EMERGENCY</b>").arg(theme::kEmergency.name());
    }
    html += "<table>";
    html += row.arg("Identity", QString("%1%2").arg(radar::toString(t->identity),
                                                    t->identityManual ? " (operator)" : " (IFF)"));
    html += row.arg("Status", QString("%1%2").arg(radar::toString(t->status),
                                                  t->isManoeuvring() ? ", manoeuvring" : ""));
    html += row.arg("Position", QString("%1° / %2 NM").arg(polar.bearing_deg, 5, 'f', 1, QChar('0'))
                                    .arg(units::metresToNm(polar.range_m), 0, 'f', 1));
    html += row.arg("Course / speed", QString("%1° / %2 kt")
                                          .arg(static_cast<int>(std::lround(t->heading())) % 360, 3, 10, QChar('0'))
                                          .arg(std::lround(units::mpsToKnots(t->speed()))));
    html += row.arg("Altitude", fl);
    html += row.arg("SSR code", ssr);
    const auto& alerts = engine_->alerts();
    if (alerts.hasAlert(t->trackNumber)) {
        html += row.arg("Alert", alerts.hasUnacknowledged(t->trackNumber)
                                     ? "<b style='color:#ff6060'>ACTIVE \u2014 right-click to acknowledge</b>"
                                     : QString("acknowledged"));
    }
    html += row.arg("Updates", QString("%1 (last %2 s ago)")
                                   .arg(t->hits)
                                   .arg(engine_->sensor().currentTime() - t->lastUpdate_s, 0, 'f', 1));
    html += "</table>";
    details_->setText(html);
}

void MainWindow::updateAlerts() {
    const auto& monitor = engine_->alerts();
    QStringList active;
    int acknowledged = 0;
    for (const radar::Alert& a : monitor.alerts()) {
        if (a.acknowledged) {
            ++acknowledged;
            continue;
        }
        const radar::Track* t = engine_->tracker().findByTrackNumber(a.trackNumber);
        if (t == nullptr) {
            continue;
        }
        if (a.type == radar::AlertType::Emergency) {
            active << QString("%1 SQUAWK %2")
                          .arg(trackNumberText(a.trackNumber))
                          .arg(t->squawk.value_or(0), 4, 10, QChar('0'));
        } else {
            active << QString("%1 %2 INSIDE %3 NM")
                          .arg(trackNumberText(a.trackNumber),
                               QString(radar::toString(t->identity)).toUpper())
                          .arg(std::lround(units::metresToNm(monitor.zoneRange())));
        }
    }
    QString text = active.isEmpty() ? QString() : "\u26a0 " + active.join("   \u26a0 ");
    if (acknowledged > 0) {
        text += QString("   <span style='color:#999'>(%1 acknowledged)</span>").arg(acknowledged);
    }
    alertLabel_->setText(text);
}
