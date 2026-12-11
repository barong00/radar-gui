#include "app/RadarPanel.h"

#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

#include "app/Format.h"
#include "app/RadarEngine.h"
#include "app/Theme.h"

using radar::Health;
using radar::RadarMode;
using radar::Subsystem;

namespace {

// Select the item with this value, adding it if the list does not have it
// (a recording may use values the live sensor does not offer).
void showValue(QComboBox* box, const QVariant& value, const QString& text) {
    int i = box->findData(value);
    if (i < 0) {
        box->addItem(text, value);
        i = box->count() - 1;
    }
    box->setCurrentIndex(i);
}

}  // namespace

RadarPanel::RadarPanel(const RadarEngine& engine, QWidget* parent)
    : QWidget(parent), engine_(engine) {
    auto* control = new QGroupBox("Radar control", this);
    mode_ = new QComboBox(control);
    mode_->addItem("Operate", static_cast<int>(RadarMode::Operate));
    mode_->addItem("Standby", static_cast<int>(RadarMode::Standby));
    mode_->setToolTip("Standby: the antenna turns but the transmitter is off");
    rotation_ = new QComboBox(control);
    rotation_->setToolTip("Faster: more frequent updates, but fewer pulses on each target");
    range_ = new QComboBox(control);
    range_->setToolTip("Shorter: a higher pulse rate and better detection inside it");
    auto* form = new QFormLayout(control);
    form->addRow("Mode", mode_);
    form->addRow("Antenna", rotation_);
    form->addRow("Range", range_);
    for (QComboBox* box : {mode_, rotation_, range_}) {
        // activated: only the operator's choices, not refresh().
        connect(box, qOverload<int>(&QComboBox::activated), this,
                [this] { emit configureRequested(chosenSettings()); });
    }

    auto* status = new QGroupBox("System status", this);
    auto* grid = new QGridLayout(status);
    grid->addWidget(new QLabel("<i>Unit</i>", status), 0, 0);
    grid->addWidget(new QLabel("<i>Status</i>", status), 0, 1);
    auto* simulate = new QLabel("<i>Simulate</i>", status);
    simulate->setToolTip("Inject a fault into the simulator (training and testing)");
    grid->addWidget(simulate, 0, 2);
    for (Subsystem unit : radar::kSubsystems) {
        const auto i = static_cast<std::size_t>(unit);
        const int row = static_cast<int>(i) + 1;
        health_[i] = new QLabel(status);
        fault_[i] = new QComboBox(status);
        for (Health h : {Health::Ok, Health::Degraded, Health::Failed}) {
            fault_[i]->addItem(radar::toString(h), static_cast<int>(h));
        }
        connect(fault_[i], qOverload<int>(&QComboBox::activated), this, [this, unit, i](int idx) {
            emit faultRequested(unit, static_cast<Health>(fault_[i]->itemData(idx).toInt()));
        });
        grid->addWidget(new QLabel(radar::toString(unit), status), row, 0);
        grid->addWidget(health_[i], row, 1);
        grid->addWidget(fault_[i], row, 2);
    }
    summary_ = new QLabel(status);
    summary_->setWordWrap(true);
    acknowledge_ = new QPushButton("Acknowledge", status);
    acknowledge_->setToolTip("Acknowledge the radar alarms (Ack all also does)");
    connect(acknowledge_, &QPushButton::clicked, this, &RadarPanel::acknowledgeRequested);
    const int last = static_cast<int>(radar::kSubsystems.size()) + 1;
    grid->addWidget(summary_, last, 0, 1, 2);
    grid->addWidget(acknowledge_, last, 2);
    classifier_ = new QLabel(status);
    classifier_->setWordWrap(true);
    classifier_->setToolTip("Target type classifier, trained on simulated data only");
    grid->addWidget(new QLabel("Classifier", status), last + 1, 0);
    grid->addWidget(classifier_, last + 1, 1, 1, 2);
    grid->setColumnStretch(1, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(control);
    layout->addWidget(status);
    layout->addStretch(1);

    connect(&engine_, &RadarEngine::updated, this, &RadarPanel::refresh);
    connect(&engine_, &RadarEngine::sessionChanged, this, &RadarPanel::rebuildChoices);
    rebuildChoices();
}

void RadarPanel::rebuildChoices() {
    const radar::SensorCapabilities allowed = engine_.sensor().capabilities();
    rotation_->clear();
    for (double period : allowed.rotationPeriods_s) {
        rotation_->addItem(format::rpm(period), period);
    }
    range_->clear();
    for (double range : allowed.ranges_m) {
        range_->addItem(format::rangeNm(range), range);
    }
    const bool live = !engine_.isReplay();
    for (QComboBox* box : {mode_, rotation_, range_}) {
        box->setEnabled(live && allowed.configurable());
    }
    for (QComboBox* box : fault_) {
        box->setEnabled(live);
    }
    refresh();
}

void RadarPanel::refresh() {
    const radar::SensorStatus status = engine_.sensor().status();
    const radar::RadarSettings& s = status.settings;
    showValue(mode_, static_cast<int>(s.mode), radar::toString(s.mode));
    showValue(rotation_, s.rotationPeriod_s, format::rpm(s.rotationPeriod_s));
    showValue(range_, s.range_m, format::rangeNm(s.range_m));

    const auto& alarms = engine_.systemAlarms();
    for (Subsystem unit : radar::kSubsystems) {
        const auto i = static_cast<std::size_t>(unit);
        const Health h = status.of(unit);
        QString text = radar::toString(h);
        QColor colour = theme::healthColour(h);
        if (h == Health::Ok && unit == Subsystem::Transmitter && s.mode == RadarMode::Standby) {
            text = "Standby";
            colour = theme::kOverlayText;
        }
        if (alarms.hasUnacknowledged(unit)) {
            text += h == Health::Ok ? " (recovered, not acknowledged)" : " (not acknowledged)";
        }
        health_[i]->setText(text);
        health_[i]->setStyleSheet(QString("color: %1; font-weight: %2;")
                                      .arg(colour.name(), h == Health::Ok ? "normal" : "bold"));
        showValue(fault_[i], static_cast<int>(h), radar::toString(h));
    }

    QString summary;
    if (!status.detecting()) {
        summary = s.mode == RadarMode::Standby ? "Not transmitting." : "NO RADAR DATA.";
    } else if (std::find(status.health.begin(), status.health.end(), Health::Degraded) !=
               status.health.end()) {
        summary = "Reduced performance.";
    } else {
        summary = "All units working.";
    }
    summary_->setText(summary);
    classifier_->setText(engine_.classifierStatus());
    classifier_->setStyleSheet(engine_.classifierAvailable()
                                   ? QString()
                                   : QString("color: %1;").arg(theme::kAlertRing.name()));
    acknowledge_->setEnabled(alarms.unacknowledgedCount() > 0);
}

radar::RadarSettings RadarPanel::chosenSettings() const {
    return {static_cast<RadarMode>(mode_->currentData().toInt()), rotation_->currentData().toDouble(),
            range_->currentData().toDouble()};
}
