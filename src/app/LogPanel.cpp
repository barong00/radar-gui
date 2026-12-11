#include "app/LogPanel.h"

#include <QCheckBox>
#include <QHeaderView>
#include <QLabel>
#include <QScrollBar>
#include <QSortFilterProxyModel>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>

#include "app/Format.h"
#include "app/LogModel.h"
#include "app/RadarEngine.h"
#include "core/Units.h"

namespace units = radar::units;

namespace {

// Keep the newest line in view, unless the operator has scrolled up to read.
void followNewestRow(QTableView* table) {
    QScrollBar* bar = table->verticalScrollBar();
    bar->setProperty("atEnd", true);
    QObject::connect(bar, &QScrollBar::valueChanged, bar,
                     [bar](int value) { bar->setProperty("atEnd", value == bar->maximum()); });
    QObject::connect(bar, &QScrollBar::rangeChanged, bar, [bar](int, int maximum) {
        if (bar->property("atEnd").toBool()) {
            bar->setValue(maximum);
        }
    });
}

QTableView* createTable(QAbstractItemModel* model, QWidget* parent) {
    auto* table = new QTableView(parent);
    table->setModel(model);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setWordWrap(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(20);
    table->horizontalHeader()->setStretchLastSection(true);
    // Fixed widths: measuring every row on each refresh would be wasteful.
    const QFontMetrics fm(table->font());
    for (int c = 0; c < LogModel::Event; ++c) {
        const QString header = model->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString();
        const QString widest = c == LogModel::Time ? "00:00:00" : "000.0";
        table->setColumnWidth(
            c, std::max(fm.horizontalAdvance(header), fm.horizontalAdvance(widest)) + 14);
    }
    followNewestRow(table);
    return table;
}

}  // namespace

LogPanel::LogPanel(const RadarEngine& engine, QWidget* parent)
    : QTabWidget(parent), engine_(engine) {
    events_ = new LogModel(engine_, LogModel::kAllTracks, this);
    track_ = new LogModel(engine_, 0, this);
    addTab(buildEventPage(), "Events");
    trackPage_ = addTab(buildTrackPage(), "Track");
    connect(&engine_, &RadarEngine::updated, this, &LogPanel::updateSummary);
    connect(&engine_, &RadarEngine::sessionChanged, this, &LogPanel::updateSummary);
    updateSummary();
}

int LogPanel::followedTrack() const { return track_->trackNumber(); }

void LogPanel::followTrack(int trackNumber) {
    track_->setTrackNumber(trackNumber);
    track_->refreshNow();
    updateSummary();
    setCurrentIndex(trackPage_);
}

void LogPanel::reset() {
    track_->setTrackNumber(0);
    events_->refreshNow();
    updateSummary();
    setCurrentIndex(0);
}

QWidget* LogPanel::buildEventPage() {
    auto* page = new QWidget(this);

    auto* filter = new QSortFilterProxyModel(page);
    filter->setSourceModel(events_);
    filter->setFilterRole(LogModel::IsAlertRole);
    auto* alertsOnly = new QCheckBox("Alerts only", page);
    connect(alertsOnly, &QCheckBox::toggled, filter,
            [filter](bool on) { filter->setFilterFixedString(on ? "true" : ""); });

    QTableView* table = createTable(filter, page);
    for (int c : {LogModel::Course, LogModel::Speed, LogModel::FlightLevel}) {
        table->hideColumn(c);
    }
    table->setToolTip("Double-click an event to follow its track");
    connect(table, &QTableView::doubleClicked, this, [this](const QModelIndex& index) {
        const int tn = index.data(LogModel::TrackNumberRole).toInt();
        if (tn != 0) {
            emit trackActivated(tn);
        }
    });

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(alertsOnly);
    layout->addWidget(table, 1);
    return page;
}

QWidget* LogPanel::buildTrackPage() {
    auto* page = new QWidget(this);
    summary_ = new QLabel(page);

    QTableView* table = createTable(track_, page);
    table->hideColumn(LogModel::TrackNo);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(summary_);
    layout->addWidget(table, 1);
    return page;
}

void LogPanel::updateSummary() {
    const int tn = followedTrack();
    const radar::TrackRecord* r = engine_.log().track(tn);
    if (r == nullptr) {
        setTabText(trackPage_, "Track");
        summary_->setText("Select a track to follow it here.");
        return;
    }
    setTabText(trackPage_,
               QString("Track %1%2").arg(format::trackNumber(tn), r->lost ? " (lost)" : ""));
    summary_->setText(QString("First shown %1,  %2 updates,  closest %3 NM at %4")
                          .arg(format::simTime(r->firstSeen_s))
                          .arg(r->updates)
                          .arg(units::metresToNm(r->closestRange_m), 0, 'f', 1)
                          .arg(format::simTime(r->closest_s)));
}
