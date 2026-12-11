#include "app/MainWindow.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QSlider>
#include <QToolButton>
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
#include <sstream>

#include "app/Format.h"
#include "app/LogPanel.h"
#include "app/Options.h"
#include "app/PpiWidget.h"
#include "app/RadarEngine.h"
#include "app/RadarPanel.h"
#include "app/Theme.h"
#include "app/TrackTableModel.h"
#include "core/AlertMonitor.h"
#include "core/Recording.h"
#include "core/Simulator.h"
#include "core/Units.h"

namespace units = radar::units;
using Layer = PpiWidget::Layer;

namespace {

// Raise when docks are added or removed: an older saved layout is then ignored.
constexpr int kLayoutVersion = 2;
constexpr const char* kRecordingFilter = "Radar recordings (*.radarrec);;All files (*)";

RadarEngine::SensorFactory simulatorFactory(std::uint32_t seed) {
    return [seed] {
        return std::make_unique<radar::Simulator>(radar::RadarParams{}, radar::defaultScenario(),
                                                  seed);
    };
}

}  // namespace

MainWindow::MainWindow(std::uint32_t seed, const QString& modelPath, QWidget* parent)
    : QMainWindow(parent), seed_(seed) {
    setWindowTitle("Radar GUI — Air Surveillance Display");

    engine_ = new RadarEngine(simulatorFactory(seed_), this);
    // Without a model the radar works as before; the Radar panel says why.
    const QString modelError = engine_->loadClassifier(modelPath);
    if (!modelError.isEmpty()) {
        qWarning("Target classification is off: %s", qPrintable(modelError));
    }
    ppi_ = new PpiWidget(*engine_, this);
    setCentralWidget(ppi_);

    buildToolBar();
    buildTrackDock();
    buildLogDock();
    buildRadarDock();
    buildReplayBar();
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
    restoreState(settings.value("window/state").toByteArray(), kLayoutVersion);
    replayBar_->setVisible(false);  // the saved layout may come from a replay
}

MainWindow::~MainWindow() = default;

void MainWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("window/geometry", saveGeometry());
    settings.setValue("window/state", saveState(kLayoutVersion));
    QMainWindow::closeEvent(event);
}

// --------------------------------------------------------------- layout

void MainWindow::buildToolBar() {
    QToolBar* tb = addToolBar("Controls");
    toolBar_ = tb;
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
    for (int nm : options::kRangeScalesNm) {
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
    restartAction_ = tb->addAction("Restart");
    restartAction_->setToolTip("Restart the scenario with the same seed");
    connect(restartAction_, &QAction::triggered, this, &MainWindow::restartScenario);

    auto* menu = new QMenu(this);
    QAction* save = menu->addAction("Save recording...");
    save->setShortcut(QKeySequence::Save);
    save->setToolTip("Save the radar data of the live session (up to the last 4 hours)");
    connect(save, &QAction::triggered, this, &MainWindow::saveRecordingDialog);
    QAction* replay = menu->addAction("Replay this session");
    connect(replay, &QAction::triggered, this, &MainWindow::replayThisSession);
    QAction* open = menu->addAction("Open recording...");
    open->setShortcut(QKeySequence::Open);
    connect(open, &QAction::triggered, this, &MainWindow::openRecordingDialog);
    addActions({save, open});  // shortcuts work while the menu is closed
    auto* button = new QToolButton(tb);
    button->setText("Recording");
    button->setToolTip("The live radar data is always recorded. Save it, or replay it.");
    button->setMenu(menu);
    button->setPopupMode(QToolButton::InstantPopup);
    tb->addWidget(button);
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
    details_->setMinimumHeight(245);  // all rows, including the alert

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(table_);
    splitter->addWidget(details_);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    trackDock_ = new QDockWidget("Tracks", this);
    trackDock_->setObjectName("tracksDock");
    trackDock_->setWidget(splitter);
    trackDock_->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::RightDockWidgetArea, trackDock_);
    resizeDocks({trackDock_}, {560}, Qt::Horizontal);
}

void MainWindow::buildLogDock() {
    logPanel_ = new LogPanel(*engine_, this);
    connect(logPanel_, &LogPanel::trackActivated, this, [this](int tn) {
        if (engine_->tracker().findByTrackNumber(tn) != nullptr) {
            ppi_->setSelectedTrack(tn);
        }
        logPanel_->followTrack(tn);  // the record of a lost track can still be read
    });

    logDock_ = new QDockWidget("Log", this);
    logDock_->setObjectName("logDock");
    logDock_->setWidget(logPanel_);
    addDockWidget(Qt::RightDockWidgetArea, logDock_);
    resizeDocks({trackDock_, logDock_}, {560, 300}, Qt::Vertical);

    QAction* toggle = logDock_->toggleViewAction();
    toggle->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_L));
    toggle->setToolTip("Show / hide the event and track log (Ctrl+L)");
    toolBar_->addAction(toggle);
}

void MainWindow::buildRadarDock() {
    radarPanel_ = new RadarPanel(*engine_, this);
    connect(radarPanel_, &RadarPanel::configureRequested, engine_, &RadarEngine::configureRadar);
    connect(radarPanel_, &RadarPanel::faultRequested, engine_, &RadarEngine::simulateFault);
    connect(radarPanel_, &RadarPanel::acknowledgeRequested, engine_,
            &RadarEngine::acknowledgeSystemAlarms);

    radarDock_ = new QDockWidget("Radar", this);
    radarDock_->setObjectName("radarDock");
    radarDock_->setWidget(radarPanel_);
    addDockWidget(Qt::RightDockWidgetArea, radarDock_);
    tabifyDockWidget(logDock_, radarDock_);
    logDock_->raise();

    QAction* toggle = radarDock_->toggleViewAction();
    toggle->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    toggle->setToolTip("Show / hide radar control and system status (Ctrl+R)");
    toolBar_->addAction(toggle);
}

void MainWindow::buildReplayBar() {
    replayBar_ = new QToolBar("Replay", this);
    replayBar_->setObjectName("replayBar");
    replayBar_->setMovable(false);
    replayBar_->toggleViewAction()->setVisible(false);  // shown only during a replay
    addToolBar(Qt::BottomToolBarArea, replayBar_);

    auto* label = new QLabel(" REPLAY ", replayBar_);
    label->setStyleSheet("font-weight: bold;");
    replayBar_->addWidget(label);
    replaySlider_ = new QSlider(Qt::Horizontal, replayBar_);
    replaySlider_->setTracking(false);  // seek on release, not while dragging
    replaySlider_->setSingleStep(5);
    replaySlider_->setPageStep(60);
    replaySlider_->setToolTip("Drag or click to jump. Going back computes the picture again.");
    replayBar_->addWidget(replaySlider_);
    replayTime_ = new QLabel(replayBar_);
    replayTime_->setMinimumWidth(150);
    replayBar_->addWidget(replayTime_);
    QAction* live = replayBar_->addAction("Back to live");
    live->setToolTip("Leave the replay. The live picture continues where it was.");
    connect(live, &QAction::triggered, this, &MainWindow::backToLive);

    connect(replaySlider_, &QSlider::valueChanged, this, [this](int value) {
        if (engine_->isReplay()) {
            engine_->seekReplay(engine_->sensor().recordedSpan()->start_s + value);
        }
    });
    connect(replaySlider_, &QSlider::sliderMoved, this, [this](int value) {
        if (engine_->isReplay()) {
            replayTime_->setText(
                QString("to %1").arg(format::simTime(engine_->sensor().recordedSpan()->start_s + value)));
        }
    });
    replayBar_->setVisible(false);
}

void MainWindow::updateReplayBar() {
    const auto span = engine_->sensor().recordedSpan();
    replayBar_->setVisible(span.has_value());
    restartAction_->setEnabled(!span);
    if (!span || replaySlider_->isSliderDown()) {
        return;
    }
    const QSignalBlocker block(replaySlider_);
    replaySlider_->setRange(0, static_cast<int>(span->end_s - span->start_s));
    replaySlider_->setValue(static_cast<int>(engine_->now() - span->start_s));
    replayTime_->setText(
        QString("%1 / %2").arg(format::simTime(engine_->now()), format::simTime(span->end_s)));
}

QString MainWindow::saveRecording(const QString& path) {
    const radar::Recording& recording = engine_->liveRecording();
    if (recording.empty()) {
        return "Nothing has been recorded yet.";
    }
    std::ostringstream text;
    radar::writeRecording(text, recording);
    QSaveFile file(path);  // replaces the old file only once the new one is complete
    const std::string& bytes = text.str();
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(bytes.data(), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size()) ||
        !file.commit()) {
        return QString("Could not write %1: %2").arg(path, file.errorString());
    }
    return {};
}

QString MainWindow::openRecording(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QString("Could not open %1: %2").arg(path, file.errorString());
    }
    const QByteArray bytes = file.readAll();
    std::istringstream text(std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())));
    std::string error;
    auto recording = radar::readRecording(text, error);
    if (!recording) {
        return QString("%1: %2").arg(QFileInfo(path).fileName(), QString::fromStdString(error));
    }
    if (recording->empty()) {
        return QString("%1 contains no radar data.").arg(QFileInfo(path).fileName());
    }
    ppi_->setSelectedTrack(0);
    replayName_ = QFileInfo(path).fileName();
    engine_->startReplay(std::make_shared<const radar::Recording>(std::move(*recording)));
    logPanel_->reset();
    return {};
}

void MainWindow::saveRecordingDialog() {
    const QString path = QFileDialog::getSaveFileName(this, "Save recording",
                                                      "session.radarrec", kRecordingFilter);
    if (path.isEmpty()) {
        return;
    }
    const QString error = saveRecording(path);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, "Save recording", error);
    }
}

void MainWindow::openRecordingDialog() {
    const QString path = QFileDialog::getOpenFileName(this, "Open recording", {}, kRecordingFilter);
    if (path.isEmpty()) {
        return;
    }
    const QString error = openRecording(path);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, "Open recording", error);
    }
}

void MainWindow::replayThisSession() {
    if (engine_->liveRecording().empty()) {
        return;
    }
    ppi_->setSelectedTrack(0);
    replayName_ = "this session";
    engine_->startReplay(std::make_shared<const radar::Recording>(engine_->liveRecording()));
    logPanel_->reset();
}

void MainWindow::backToLive() {
    ppi_->setSelectedTrack(0);
    engine_->stopReplay();
    logPanel_->reset();
}

void MainWindow::buildStatusBar() {
    alertLabel_ = new QLabel(this);
    alertLabel_->setTextFormat(Qt::RichText);
    // A long alert list must not force the window wider.
    alertLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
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
    updateReplayBar();

    // A new radar fault brings the system status to the front.
    const int faults = engine_->systemAlarms().unacknowledgedCount();
    if (faults > unacknowledgedSystemAlarms_) {
        radarDock_->raise();
    }
    unacknowledgedSystemAlarms_ = faults;

    int shown = 0;
    for (const auto& t : engine_->tracker().tracks()) {
        shown += t.isDisplayed() ? 1 : 0;
    }
    const QString source =
        engine_->isReplay() ? QString("Replay: %1").arg(replayName_) : QString("Seed %1").arg(seed_);
    statsLabel_->setText(
        QString("  Tracks %1   %2   x%3 ").arg(shown).arg(source).arg(engine_->timeScale()));
}

void MainWindow::onScopeSelection(int trackNumber) {
    selectRowForTrack(trackNumber);
    updateDetails();
    if (trackNumber != 0) {
        logPanel_->followTrack(trackNumber);
    }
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
                                       .arg(format::bearing(bearing_deg))
                                       .arg(units::metresToNm(range_m), 0, 'f', 1)
                                 : QString());
}

void MainWindow::restartScenario() {
    ppi_->setSelectedTrack(0);
    engine_->restart(simulatorFactory(seed_));
    logPanel_->reset();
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
                       .arg(theme::identityColour(t->identity).name(), format::trackNumber(t->trackNumber));
    if (t->isEmergency()) {
        html += QString(" <b style='color:%1'>EMERGENCY</b>").arg(theme::kEmergency.name());
    }
    html += "<table>";
    html += row.arg("Identity", QString("%1%2").arg(radar::toString(t->identity),
                                                    t->identityManual ? " (operator)" : " (IFF)"));
    html += row.arg("Class", classificationText(t->trackNumber));
    html += row.arg("Status", QString("%1%2").arg(radar::toString(t->status),
                                                  t->isManoeuvring() ? ", manoeuvring" : ""));
    html += row.arg("Position", QString("%1° / %2 NM").arg(format::bearing(polar.bearing_deg))
                                    .arg(units::metresToNm(polar.range_m), 0, 'f', 1));
    html += row.arg("Course / speed", QString("%1° / %2 kt")
                                          .arg(static_cast<int>(std::lround(t->heading())) % 360, 3, 10, QChar('0'))
                                          .arg(std::lround(units::mpsToKnots(t->speed()))));
    html += row.arg("Altitude", fl);
    html += row.arg("SSR code", ssr);
    if (const auto f = engine_->features(t->trackNumber)) {
        const double dbsm = (*f)[6];  // rcs_mean_dbsm
        html += row.arg("RCS", QString("%1 m\u00b2 (%2 dBsm, measured)")
                                   .arg(std::pow(10.0, dbsm / 10.0), 0, 'g', 2)
                                   .arg(dbsm, 0, 'f', 1));
    }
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

QString MainWindow::classificationText(int trackNumber) const {
    if (!engine_->classifierAvailable()) {
        return "<span style='color:#999'>n/a (no classifier model)</span>";
    }
    const auto c = engine_->classification(trackNumber);
    if (!c) {
        return "<span style='color:#999'>pending (needs a few radar updates)</span>";
    }
    const int percent = static_cast<int>(std::lround(c->confidence * 100.0));
    const int threshold = static_cast<int>(std::lround(engine_->classifierThreshold() * 100.0));
    if (c->targetClass == radar::TargetClass::Unknown) {
        return QString("<b style='color:%1'>Unknown</b> (best guess %2 %3 %, below %4 %)")
            .arg(theme::kAlertRing.name(), radar::toString(c->bestGuess))
            .arg(percent)
            .arg(threshold);
    }
    const QString level = c->confidence >= 0.8 ? "high" : "medium";
    return QString("<b>%1</b> \u2014 confidence %2 % (%3)")
        .arg(radar::toString(c->targetClass))
        .arg(percent)
        .arg(level);
}

void MainWindow::updateAlerts() {
    const auto& monitor = engine_->alerts();
    QStringList active;
    QStringList lost;  // after the live alerts: those still need a reaction now
    int acknowledged = 0;
    // The radar first: without it, no track can be trusted.
    for (const radar::SystemAlarm& a : engine_->systemAlarms().alarms()) {
        if (a.acknowledged) {
            ++acknowledged;
            continue;
        }
        const QString text = QString("%1 %2").arg(radar::toString(a.unit), radar::toString(a.health))
                                 .toUpper();
        (a.recovered ? lost : active) << (a.recovered ? text + " (RECOVERED)" : text);
    }
    for (const radar::Alert& a : monitor.alerts()) {
        if (a.acknowledged) {
            ++acknowledged;
            continue;
        }
        QString text;
        if (a.type == radar::AlertType::Emergency) {
            text = QString("%1 SQUAWK %2")
                       .arg(format::trackNumber(a.trackNumber))
                       .arg(a.squawk.value_or(0), 4, 10, QChar('0'));
        } else {
            text = QString("%1 %2 INSIDE %3 NM")
                       .arg(format::trackNumber(a.trackNumber),
                            QString(radar::toString(a.identity)).toUpper())
                       .arg(std::lround(units::metresToNm(monitor.zoneRange())));
        }
        if (a.trackLost) {
            lost << text + " (TRACK LOST)";
        } else {
            active << text;
        }
    }
    active += lost;
    alertLabel_->setToolTip(active.join('\n'));  // complete list, if the bar is too narrow
    QString text = active.isEmpty() ? QString() : "\u26a0 " + active.join("   \u26a0 ");
    if (acknowledged > 0) {
        text += QString("   <span style='color:#999'>(%1 acknowledged)</span>").arg(acknowledged);
    }
    alertLabel_->setText(text);
}
