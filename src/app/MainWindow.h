#pragma once

#include <QMainWindow>

#include <cstdint>

class QComboBox;
class QLabel;
class QSortFilterProxyModel;
class QTableView;
class PpiWidget;
class RadarEngine;
class TrackTableModel;

// Composes the operator console: scope in the centre, track list and
// selected-track details on the right, controls in the tool bar, alerts and
// cursor read-out in the status bar. Owns no domain logic.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(std::uint32_t seed, QWidget* parent = nullptr);
    ~MainWindow() override;

    RadarEngine& engine() { return *engine_; }
    PpiWidget& scope() { return *ppi_; }

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onEngineUpdated();
    void onScopeSelection(int trackNumber);
    void onTableSelection();
    void onCursorMoved(double range_m, double bearing_deg, bool inside);
    void restartScenario();

private:
    void buildToolBar();
    void buildTrackDock();
    void buildStatusBar();
    void selectRowForTrack(int trackNumber);
    void updateDetails();
    void updateAlerts();

    std::uint32_t seed_;
    RadarEngine* engine_{nullptr};
    PpiWidget* ppi_{nullptr};
    TrackTableModel* model_{nullptr};
    QSortFilterProxyModel* proxy_{nullptr};
    QTableView* table_{nullptr};
    QLabel* details_{nullptr};
    QLabel* alertLabel_{nullptr};
    QLabel* cursorLabel_{nullptr};
    QLabel* statsLabel_{nullptr};
    QComboBox* rangeCombo_{nullptr};
    bool syncingSelection_{false};
};
