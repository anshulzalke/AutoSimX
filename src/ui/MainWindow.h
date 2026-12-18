#pragma once

#include "autosimx/core/SimulationEngine.hpp"

#include <QElapsedTimer>
#include <QMainWindow>

#include <memory>

class QCloseEvent;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace autosimx::ui {

class AnalyticsPanel;
class ControlPanel;
class EventLogPanel;
class ScenarioPanel;
class Simulation3DView;
class SimulationView;
class TelemetryPanel;

/**
 * @brief Main engineering dashboard window organizing controls, scenarios, 2D simulation view,
 *        live telemetry, real-time analytics charts, and structured event logging.
 */
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;

private slots:
    void onSimulationTick();
    void onModeSelected(autosimx::core::Mode mode);
    void onPlanAndGoRequested(autosimx::world::NodeId startId, autosimx::world::NodeId goalId);
    void onLoadScenarioRequested(const QString& filePath);
    void onObstaclePresetChanged(autosimx::world::ObstaclePreset preset);
    void onAebToggled(bool enabled);
    void onSpeedMultiplierChanged(double multiplier);
    void onExportCsvRequested();
    void onStartClicked();
    void onPauseClicked();
    void onResumeClicked();
    void onTogglePause();
    void onResetSimulation();
    void onViewMode2DClicked();
    void onViewMode3DClicked();

private:
    void setupUi();
    void loadDefaultStartupScenario();
    void saveLiveDataset();
    void applyDarkTheme();
    void syncDashboard(bool forcePanels);
    void updateStatusBar();

    std::unique_ptr<autosimx::core::SimulationEngine> engine_;
    QStackedWidget* viewStack_{nullptr};
    SimulationView* simulationView_{nullptr};
    Simulation3DView* simulation3DView_{nullptr};
    QPushButton* view2DBtn_{nullptr};
    QPushButton* view3DBtn_{nullptr};
    QPushButton* resetCameraBtn_{nullptr};
    ControlPanel* controlPanel_{nullptr};
    ScenarioPanel* scenarioPanel_{nullptr};
    TelemetryPanel* telemetryPanel_{nullptr};
    AnalyticsPanel* analyticsPanel_{nullptr};
    EventLogPanel* eventLogPanel_{nullptr};

    QTimer* tickTimer_{nullptr};
    QElapsedTimer frameTimer_;
    QElapsedTimer dashboardTimer_;

    QLabel* modeBadgeLabel_{nullptr};
    QLabel* stateBadgeLabel_{nullptr};
    QLabel* safetyBadgeLabel_{nullptr};
    QLabel* telemetryLabel_{nullptr};
};

} // namespace autosimx::ui
