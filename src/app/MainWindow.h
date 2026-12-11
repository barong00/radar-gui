#pragma once

#include <QMainWindow>

#include <cstdint>

class QAction;
class QComboBox;
class QDockWidget;
class QLabel;
class QSlider;
class QSortFilterProxyModel;
class QTableView;
class QToolBar;
class LogPanel;
class PpiWidget;
class RadarPanel;
class RadarEngine;
class TrackTableModel;

// Composes the operator console: scope in the centre, track list,
// selected-track details, log and radar panel on the right, controls in the
// tool bar, the replay bar at the bottom while a recording plays, alerts and
// cursor read-out in the status bar. Owns no domain logic.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    // The model is embedded in the program; another file can be given instead.
    static QString defaultModelPath() { return ":/models/target_classifier.forest"; }

    explicit MainWindow(std::uint32_t seed, const QString& modelPath = defaultModelPath(),
                        QWidget* parent = nullptr);
    ~MainWindow() override;

    RadarEngine& engine() { return *engine_; }
    PpiWidget& scope() { return *ppi_; }

    // Return an error message, or an empty string on success.
    QString saveRecording(const QString& path);
    QString openRecording(const QString& path);

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onEngineUpdated();
    void onScopeSelection(int trackNumber);
    void onTableSelection();
    void onCursorMoved(double range_m, double bearing_deg, bool inside);
    void restartScenario();
    void saveRecordingDialog();
    void openRecordingDialog();
    void replayThisSession();
    void backToLive();

private:
    void buildToolBar();
    void buildTrackDock();
    void buildLogDock();
    void buildRadarDock();
    void buildReplayBar();
    void updateReplayBar();
    void buildStatusBar();
    void selectRowForTrack(int trackNumber);
    void updateDetails();
    QString classificationText(int trackNumber) const;
    void updateAlerts();

    std::uint32_t seed_;
    RadarEngine* engine_{nullptr};
    PpiWidget* ppi_{nullptr};
    TrackTableModel* model_{nullptr};
    QSortFilterProxyModel* proxy_{nullptr};
    QTableView* table_{nullptr};
    QToolBar* toolBar_{nullptr};
    QDockWidget* trackDock_{nullptr};
    QDockWidget* logDock_{nullptr};
    QDockWidget* radarDock_{nullptr};
    int unacknowledgedSystemAlarms_{0};
    LogPanel* logPanel_{nullptr};
    RadarPanel* radarPanel_{nullptr};
    QToolBar* replayBar_{nullptr};
    QSlider* replaySlider_{nullptr};
    QLabel* replayTime_{nullptr};
    QAction* restartAction_{nullptr};
    QString replayName_;
    QLabel* details_{nullptr};
    QLabel* alertLabel_{nullptr};
    QLabel* cursorLabel_{nullptr};
    QLabel* statsLabel_{nullptr};
    QComboBox* rangeCombo_{nullptr};
    bool syncingSelection_{false};
};
