#pragma once

#include <QWidget>

#include <array>

#include "core/SensorStatus.h"

class QComboBox;
class QLabel;
class QPushButton;
class RadarEngine;

// Radar control and system status: operating mode and the parameters the
// sensor allows, the health of each subsystem, and (simulator only) fault
// injection for training and testing.
//
// Like every other view it only reads the engine; changes go out as signals.
// During a replay it shows the recorded values and cannot change anything.
class RadarPanel : public QWidget {
    Q_OBJECT

public:
    explicit RadarPanel(const RadarEngine& engine, QWidget* parent = nullptr);

signals:
    void configureRequested(const radar::RadarSettings& settings);
    void faultRequested(radar::Subsystem unit, radar::Health health);
    void acknowledgeRequested();

private:
    void rebuildChoices();  // the allowed values depend on the sensor
    void refresh();
    radar::RadarSettings chosenSettings() const;

    const RadarEngine& engine_;
    QComboBox* mode_{nullptr};
    QComboBox* rotation_{nullptr};
    QComboBox* range_{nullptr};
    QLabel* summary_{nullptr};
    QLabel* classifier_{nullptr};
    QPushButton* acknowledge_{nullptr};
    std::array<QLabel*, radar::kSubsystems.size()> health_{};
    std::array<QComboBox*, radar::kSubsystems.size()> fault_{};
};
