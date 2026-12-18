#include "MainWindow.h"

#include "AnalyticsPanel.h"
#include "ControlPanel.h"
#include "EventLogPanel.h"
#include "ScenarioPanel.h"
#include "Simulation3DView.h"
#include "SimulationView.h"
#include "TelemetryPanel.h"

#include "autosimx/analytics/AIStateExporter.hpp"
#include "autosimx/scenario/ScenarioLoader.hpp"

#include <QButtonGroup>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDockWidget>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QtMath>

namespace autosimx::ui {

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent),
      engine_(std::make_unique<autosimx::core::SimulationEngine>()) {
    setupUi();
    applyDarkTheme();

    const auto& cfg = engine_->config();
    simulationView_->setVehicleDimensions(cfg.vehicleLength, cfg.vehicleWidth, cfg.wheelbase);
    simulationView_->setRoadGraph(engine_->roadGraph());
    controlPanel_->populateNodes(engine_->roadGraph().nodes());
    loadDefaultStartupScenario();
    syncDashboard(true);

    frameTimer_.start();
    dashboardTimer_.start();
    tickTimer_ = new QTimer(this);
    tickTimer_->setTimerType(Qt::PreciseTimer);
    connect(tickTimer_, &QTimer::timeout, this, &MainWindow::onSimulationTick);
    tickTimer_->start(16);
}

MainWindow::~MainWindow() = default;

void MainWindow::setupUi() {
    setWindowTitle("AutoSimX — 2D Autonomous Vehicle Simulator");
    resize(1520, 940);
    setDockNestingEnabled(true);

    // Central viewport with 2D / 3D View Toggle bar + QStackedWidget
    auto* centerWidget = new QWidget(this);
    auto* centerLayout = new QVBoxLayout(centerWidget);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(0);

    auto* viewBar = new QWidget(centerWidget);
    viewBar->setStyleSheet("background-color: #111827; border-bottom: 1px solid #1e293b;");
    auto* viewBarLayout = new QHBoxLayout(viewBar);
    viewBarLayout->setContentsMargins(10, 4, 10, 4);
    viewBarLayout->setSpacing(6);

    auto* viewLabel = new QLabel("Viewport:", viewBar);
    view2DBtn_ = new QPushButton("2D Top-Down", viewBar);
    view3DBtn_ = new QPushButton("3D Intersection", viewBar);
    view2DBtn_->setCheckable(true);
    view3DBtn_->setCheckable(true);
    view2DBtn_->setChecked(true);

    auto* viewGroup = new QButtonGroup(this);
    viewGroup->setExclusive(true);
    viewGroup->addButton(view2DBtn_);
    viewGroup->addButton(view3DBtn_);

    resetCameraBtn_ = new QPushButton("Reset Camera", viewBar);
    resetCameraBtn_->setVisible(false);

    viewBarLayout->addWidget(viewLabel);
    viewBarLayout->addWidget(view2DBtn_);
    viewBarLayout->addWidget(view3DBtn_);
    viewBarLayout->addStretch(1);
    viewBarLayout->addWidget(resetCameraBtn_);

    viewStack_ = new QStackedWidget(centerWidget);
    simulationView_ = new SimulationView(viewStack_);
    simulation3DView_ = new Simulation3DView(viewStack_);
    viewStack_->addWidget(simulationView_);
    viewStack_->addWidget(simulation3DView_);

    centerLayout->addWidget(viewBar);
    centerLayout->addWidget(viewStack_, 1);
    setCentralWidget(centerWidget);

    connect(view2DBtn_, &QPushButton::clicked, this, &MainWindow::onViewMode2DClicked);
    connect(view3DBtn_, &QPushButton::clicked, this, &MainWindow::onViewMode3DClicked);
    connect(resetCameraBtn_, &QPushButton::clicked, simulation3DView_, &Simulation3DView::resetCamera);
    connect(simulationView_, &SimulationView::pauseToggled, this, &MainWindow::onTogglePause);
    connect(simulationView_, &SimulationView::resetRequested, this, &MainWindow::onResetSimulation);

    // Left Dock: ControlPanel + ScenarioPanel
    auto* leftDock = new QDockWidget("Controls & Scenarios", this);
    leftDock->setObjectName("LeftDock");
    leftDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    leftDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    auto* leftScroll = new QScrollArea(leftDock);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);

    auto* leftContainer = new QWidget(leftScroll);
    auto* leftLayout = new QVBoxLayout(leftContainer);
    leftLayout->setContentsMargins(8, 8, 8, 8);
    leftLayout->setSpacing(10);

    controlPanel_ = new ControlPanel(leftContainer);
    const QString scenariosDir = QString::fromStdString(
        autosimx::scenario::ScenarioLoader::findScenariosDirectory(
            QCoreApplication::applicationFilePath().toStdString()
        )
    );
    scenarioPanel_ = new ScenarioPanel(scenariosDir, leftContainer);

    leftLayout->addWidget(controlPanel_);
    leftLayout->addWidget(scenarioPanel_);
    leftLayout->addStretch(1);

    leftScroll->setWidget(leftContainer);
    leftScroll->setMinimumWidth(295);
    leftDock->setWidget(leftScroll);
    addDockWidget(Qt::LeftDockWidgetArea, leftDock);

    // Right Dock: TelemetryPanel + AnalyticsPanel
    auto* rightDock = new QDockWidget("Telemetry & Analytics", this);
    rightDock->setObjectName("RightDock");
    rightDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    rightDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

    auto* rightScroll = new QScrollArea(rightDock);
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);

    auto* rightContainer = new QWidget(rightScroll);
    auto* rightLayout = new QVBoxLayout(rightContainer);
    rightLayout->setContentsMargins(8, 8, 8, 8);
    rightLayout->setSpacing(10);

    telemetryPanel_ = new TelemetryPanel(rightContainer);
    analyticsPanel_ = new AnalyticsPanel(rightContainer);

    rightLayout->addWidget(telemetryPanel_);
    rightLayout->addWidget(analyticsPanel_);
    rightLayout->addStretch(1);

    rightScroll->setWidget(rightContainer);
    rightScroll->setMinimumWidth(330);
    rightDock->setWidget(rightScroll);
    addDockWidget(Qt::RightDockWidgetArea, rightDock);

    // Bottom Dock: Live Event Log
    auto* bottomDock = new QDockWidget("Event Log", this);
    bottomDock->setObjectName("BottomDock");
    bottomDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    bottomDock->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);

    eventLogPanel_ = new EventLogPanel(bottomDock);
    eventLogPanel_->setMinimumHeight(130);
    eventLogPanel_->setMaximumHeight(220);
    bottomDock->setWidget(eventLogPanel_);
    addDockWidget(Qt::BottomDockWidgetArea, bottomDock);

    // Panel Connections
    connect(controlPanel_, &ControlPanel::startClicked, this, &MainWindow::onStartClicked);
    connect(controlPanel_, &ControlPanel::pauseClicked, this, &MainWindow::onPauseClicked);
    connect(controlPanel_, &ControlPanel::resumeClicked, this, &MainWindow::onResumeClicked);
    connect(controlPanel_, &ControlPanel::resetClicked, this, &MainWindow::onResetSimulation);
    connect(controlPanel_, &ControlPanel::modeSelected, this, &MainWindow::onModeSelected);
    connect(controlPanel_, &ControlPanel::planAndGoRequested, this, &MainWindow::onPlanAndGoRequested);
    connect(controlPanel_, &ControlPanel::obstaclePresetChanged, this, &MainWindow::onObstaclePresetChanged);
    connect(controlPanel_, &ControlPanel::aebToggled, this, &MainWindow::onAebToggled);
    connect(controlPanel_, &ControlPanel::continuousLoopToggled, this, [this](bool enabled) {
        engine_->setContinuousLoop(enabled);
        syncDashboard(true);
        simulationView_->setFocus();
    });
    connect(controlPanel_, &ControlPanel::speedMultiplierChanged, this, &MainWindow::onSpeedMultiplierChanged);

    connect(scenarioPanel_, &ScenarioPanel::loadScenarioRequested, this, &MainWindow::onLoadScenarioRequested);
    connect(analyticsPanel_, &AnalyticsPanel::exportCsvRequested, this, &MainWindow::onExportCsvRequested);
    connect(telemetryPanel_, &TelemetryPanel::vehicleSelected, this, [this](const QString& label) {
        simulation3DView_->setHighlightedVehicle(label);
    });
    connect(eventLogPanel_, &EventLogPanel::clearRequested, this, [this]() {
        engine_->clearEventLog();
        simulationView_->setFocus();
    });

    // Status Bar
    modeBadgeLabel_ = new QLabel(this);
    modeBadgeLabel_->setObjectName("StatusBadge");
    stateBadgeLabel_ = new QLabel(this);
    stateBadgeLabel_->setObjectName("StatusBadge");
    safetyBadgeLabel_ = new QLabel(this);
    safetyBadgeLabel_->setObjectName("StatusBadge");
    telemetryLabel_ = new QLabel(this);
    telemetryLabel_->setObjectName("TelemetryLabel");

    statusBar()->setSizeGripEnabled(false);
    statusBar()->addWidget(modeBadgeLabel_);
    statusBar()->addWidget(stateBadgeLabel_);
    statusBar()->addWidget(safetyBadgeLabel_);
    statusBar()->addWidget(telemetryLabel_, 1);

    simulationView_->setFocus();
}

void MainWindow::applyDarkTheme() {
    setStyleSheet(R"(
        QMainWindow {
            background-color: #0f172a;
            color: #e2e8f0;
        }
        QMainWindow::separator {
            background-color: #1e293b;
            width: 2px;
            height: 2px;
        }
        QDockWidget {
            color: #cbd5e1;
            font-weight: 700;
            font-size: 12px;
        }
        QDockWidget::title {
            background-color: #111827;
            padding: 6px 10px;
            border-bottom: 1px solid #1e293b;
        }
        QScrollArea {
            background-color: #0f172a;
        }
        QGroupBox {
            background-color: #0d1424;
            border: 1px solid #1e293b;
            border-radius: 8px;
            margin-top: 10px;
            padding-top: 6px;
            font-weight: 700;
            color: #93c5fd;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 10px;
            padding: 0 6px;
        }
        QLabel {
            color: #cbd5e1;
            font-weight: 600;
        }
        QComboBox {
            background-color: #1e293b;
            color: #f8fafc;
            border: 1px solid #334155;
            border-radius: 6px;
            padding: 4px 8px;
        }
        QComboBox QAbstractItemView {
            background-color: #1e293b;
            color: #f8fafc;
            selection-background-color: #0284c7;
        }
        QPushButton {
            background-color: #1e293b;
            color: #e2e8f0;
            border: 1px solid #334155;
            border-radius: 6px;
            padding: 5px 10px;
            font-weight: 600;
        }
        QPushButton:hover:enabled {
            background-color: #334155;
        }
        QPushButton:checked {
            background-color: #0284c7;
            border-color: #38bdf8;
            color: #ffffff;
        }
        QPushButton:disabled {
            background-color: #0f172a;
            color: #475569;
            border-color: #1e293b;
        }
        QPushButton#PrimaryButton {
            background-color: #059669;
            border-color: #10b981;
            color: #ffffff;
        }
        QPushButton#PrimaryButton:hover:enabled {
            background-color: #10b981;
        }
        QSlider::groove:horizontal {
            background: #1e293b;
            height: 6px;
            border-radius: 3px;
        }
        QSlider::handle:horizontal {
            background: #38bdf8;
            width: 14px;
            margin: -4px 0;
            border-radius: 7px;
        }
        QStatusBar {
            background-color: #0b1120;
            border-top: 1px solid #1e293b;
            color: #cbd5e1;
            padding: 4px 10px;
        }
        QLabel#StatusBadge {
            font-weight: 700;
            padding: 2px 8px;
            border-radius: 4px;
            margin-right: 6px;
        }
        QLabel#TelemetryLabel {
            font-family: "Menlo", "SF Mono", monospace;
            font-size: 12px;
            color: #e2e8f0;
        }
    )");
}

void MainWindow::onSimulationTick() {
    const qint64 elapsedNanos = frameTimer_.restart();
    const double elapsedSeconds = static_cast<double>(elapsedNanos) * 1e-9;

    if (engine_->mode() == autosimx::core::Mode::Manual) {
        const auto cmd = simulationView_->currentControlCommand(engine_->config().maxSteeringAngle);
        engine_->setControlCommand(cmd);
    }

    engine_->advance(elapsedSeconds);

    const bool forcePanels = (dashboardTimer_.elapsed() >= 80);
    if (forcePanels) {
        dashboardTimer_.restart();
    }
    syncDashboard(forcePanels);
}

void MainWindow::syncDashboard(bool forcePanels) {
    const bool braking = engine_->controlCommand().brake > 0.0;
    simulationView_->updateVehicleState(engine_->vehicleState(), braking);
    simulationView_->setTrafficLights(engine_->roadGraph().trafficLights());
    simulationView_->setTrafficVehicles(engine_->trafficVehicles());
    simulationView_->setSensorScan(engine_->lastSensorScan());

    if (engine_->mode() == autosimx::core::Mode::Autonomous && engine_->activeRoute().found) {
        simulationView_->setPlannedRoute(engine_->activeRoute().waypoints, engine_->lookAheadPoint());
        simulationView_->setLocalTrajectory(engine_->localTrajectory());
    } else {
        simulationView_->setPlannedRoute({}, std::nullopt);
        simulationView_->setLocalTrajectory({});
    }

    if (viewStack_->currentWidget() == simulation3DView_) {
        simulation3DView_->updateSnapshot(
            engine_->monitoredEgos(),
            engine_->trafficVehicles(),
            engine_->monitoringLinks(),
            engine_->roadGraph().staticObstacles(),
            engine_->roadGraph().trafficLights()
        );
    }

    updateStatusBar();

    if (forcePanels) {
        controlPanel_->syncState(
            engine_->mode(),
            engine_->isPaused(),
            engine_->activeRoute().found,
            engine_->config().emergencyBrakingEnabled,
            engine_->continuousLoop(),
            engine_->speedMultiplier()
        );
        telemetryPanel_->updateFromEngine(*engine_);
        analyticsPanel_->updateFromEngine(*engine_);
        eventLogPanel_->syncEvents(engine_->metrics().eventLog());
    }
}

void MainWindow::loadDefaultStartupScenario() {
    const QString scenariosDir = QString::fromStdString(
        autosimx::scenario::ScenarioLoader::findScenariosDirectory(
            QCoreApplication::applicationFilePath().toStdString()
        )
    );
    if (scenariosDir.isEmpty()) {
        return;
    }

    const QString targetFile = scenariosDir + "/08_3d_intersection_monitor.json";
    const auto loadResult = autosimx::scenario::ScenarioLoader::loadFromFile(
        targetFile.toStdString(),
        engine_->roadGraph()
    );
    if (!loadResult.ok) {
        return;
    }

    engine_->loadScenario(loadResult.scenario);
    engine_->pause(); // Ready on launch: user clicks Start to move all 7 vehicles

    scenarioPanel_->selectScenarioByFilename("08_3d_intersection_monitor.json");
    scenarioPanel_->setStatusMessage(
        QString("Ready: %1 (seed=%2) — Click Start").arg(QString::fromStdString(loadResult.scenario.name))
            .arg(loadResult.scenario.seed),
        false
    );
    simulationView_->setStaticObstacles(engine_->roadGraph().staticObstacles());
    onViewMode3DClicked();
}

void MainWindow::saveLiveDataset() {
    if (engine_->metrics().recordedVehicleRowCount() == 0 && engine_->stepCount() == 0) {
        return;
    }
    const std::string dataDir = autosimx::analytics::AIStateExporter::findOrCreateDataDirectory(
        QCoreApplication::applicationFilePath().toStdString()
    );
    if (dataDir.empty()) {
        return;
    }
    (void)engine_->metrics().exportVehicleLogCsv(dataDir + "/autosimx_live_log.csv");
    (void)autosimx::analytics::AIStateExporter::exportSummaryJson(*engine_, dataDir + "/autosimx_live_summary.json");
}

void MainWindow::closeEvent(QCloseEvent* event) {
    saveLiveDataset();
    QMainWindow::closeEvent(event);
}

void MainWindow::onModeSelected(autosimx::core::Mode mode) {
    engine_->setMode(mode);
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onPlanAndGoRequested(autosimx::world::NodeId startId, autosimx::world::NodeId goalId) {
    const auto result = engine_->planRoute(startId, goalId, true);
    if (!result.found) {
        syncDashboard(true);
        QMessageBox::warning(
            this,
            "Destination Unreachable",
            QString::fromStdString(result.errorMessage)
        );
        simulationView_->setFocus();
        return;
    }

    engine_->resume();
    frameTimer_.restart();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onLoadScenarioRequested(const QString& filePath) {
    const auto loadResult = autosimx::scenario::ScenarioLoader::loadFromFile(
        filePath.toStdString(),
        engine_->roadGraph()
    );

    if (!loadResult.ok) {
        const QString err = QString::fromStdString(loadResult.errorMessage);
        scenarioPanel_->setStatusMessage("Load failed: " + err, true);
        QMessageBox::warning(this, "Invalid Scenario JSON", err);
        simulationView_->setFocus();
        return;
    }

    engine_->loadScenario(loadResult.scenario);
    engine_->resume();
    frameTimer_.restart();

    const auto& sc = loadResult.scenario;
    if (sc.ego.startNode.has_value() && sc.ego.goalNode.has_value()) {
        controlPanel_->setSelectedNodes(*sc.ego.startNode, *sc.ego.goalNode);
    }

    simulationView_->setStaticObstacles(engine_->roadGraph().staticObstacles());
    eventLogPanel_->clearDisplay();
    scenarioPanel_->setStatusMessage(
        QString("Loaded: %1 (seed=%2)").arg(QString::fromStdString(sc.name)).arg(sc.seed),
        false
    );

    if (sc.secondaryEgos.size() > 0 || filePath.contains("08_3d_intersection_monitor")) {
        onViewMode3DClicked();
    }

    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onViewMode2DClicked() {
    view2DBtn_->setChecked(true);
    viewStack_->setCurrentWidget(simulationView_);
    resetCameraBtn_->setVisible(false);
    simulationView_->setFocus();
}

void MainWindow::onViewMode3DClicked() {
    view3DBtn_->setChecked(true);
    viewStack_->setCurrentWidget(simulation3DView_);
    resetCameraBtn_->setVisible(true);
    simulation3DView_->updateSnapshot(
        engine_->monitoredEgos(),
        engine_->trafficVehicles(),
        engine_->monitoringLinks(),
        engine_->roadGraph().staticObstacles(),
        engine_->roadGraph().trafficLights()
    );
}

void MainWindow::onObstaclePresetChanged(autosimx::world::ObstaclePreset preset) {
    engine_->applyObstaclePreset(preset);
    simulationView_->setStaticObstacles(engine_->roadGraph().staticObstacles());
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onAebToggled(bool enabled) {
    engine_->setEmergencyBrakingEnabled(enabled);
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onSpeedMultiplierChanged(double multiplier) {
    engine_->setSpeedMultiplier(multiplier);
    simulationView_->setFocus();
}

void MainWindow::onExportCsvRequested() {
    const bool wasPaused = engine_->isPaused();
    engine_->pause();

    const QString path = QFileDialog::getSaveFileName(
        this,
        "Export AutoSimX Analytics CSV",
        "autosimx_report.csv",
        "CSV Files (*.csv);;All Files (*)"
    );

    if (!path.isEmpty()) {
        const auto res = engine_->metrics().exportCsv(path.toStdString());
        if (res.ok) {
            QMessageBox::information(this, "CSV Export Complete", "Exported analytics report to:\n" + path);
        } else {
            QMessageBox::warning(this, "CSV Export Failed", QString::fromStdString(res.errorMessage));
        }
    }

    if (!wasPaused) {
        engine_->resume();
    }
    frameTimer_.restart();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onStartClicked() {
    engine_->resume();
    frameTimer_.restart();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onPauseClicked() {
    engine_->pause();
    saveLiveDataset();
    frameTimer_.restart();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onResumeClicked() {
    engine_->resume();
    frameTimer_.restart();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onTogglePause() {
    engine_->togglePause();
    if (engine_->isPaused()) {
        saveLiveDataset();
    }
    frameTimer_.restart();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::onResetSimulation() {
    saveLiveDataset();
    engine_->reset();
    frameTimer_.restart();
    simulationView_->setStaticObstacles(engine_->roadGraph().staticObstacles());
    eventLogPanel_->clearDisplay();
    syncDashboard(true);
    simulationView_->setFocus();
}

void MainWindow::updateStatusBar() {
    const bool isAuto = (engine_->mode() == autosimx::core::Mode::Autonomous);
    modeBadgeLabel_->setText(isAuto ? "AUTONOMOUS" : "MANUAL");
    modeBadgeLabel_->setStyleSheet(
        isAuto
            ? "background-color: #1e3a8a; color: #93c5fd; border: 1px solid #3b82f6;"
            : "background-color: #334155; color: #e2e8f0; border: 1px solid #64748b;"
    );

    const bool paused = engine_->isPaused();
    stateBadgeLabel_->setText(paused ? "PAUSED" : "RUNNING");
    stateBadgeLabel_->setStyleSheet(
        paused
            ? "background-color: #78350f; color: #fde68a; border: 1px solid #f59e0b;"
            : "background-color: #064e3b; color: #6ee7b7; border: 1px solid #10b981;"
    );

    switch (engine_->plannerStatus()) {
    case autosimx::core::PlannerStatus::NoRoute:
        safetyBadgeLabel_->setText("NO ROUTE");
        safetyBadgeLabel_->setStyleSheet("background-color: #1e293b; color: #94a3b8; border: 1px solid #475569;");
        break;
    case autosimx::core::PlannerStatus::FollowingPath:
        safetyBadgeLabel_->setText("FOLLOWING PATH");
        safetyBadgeLabel_->setStyleSheet("background-color: #0c4a6e; color: #7dd3fc; border: 1px solid #0ea5e9;");
        break;
    case autosimx::core::PlannerStatus::AvoidingObstacle:
        safetyBadgeLabel_->setText("AVOIDING OBSTACLE");
        safetyBadgeLabel_->setStyleSheet("background-color: #365314; color: #bef264; border: 1px solid #84cc16;");
        break;
    case autosimx::core::PlannerStatus::SafeStop:
        safetyBadgeLabel_->setText("SAFE STOP");
        safetyBadgeLabel_->setStyleSheet("background-color: #7c2d12; color: #fdba74; border: 1px solid #f97316;");
        break;
    case autosimx::core::PlannerStatus::EmergencyBrake:
        safetyBadgeLabel_->setText("EMERGENCY BRAKE");
        safetyBadgeLabel_->setStyleSheet("background-color: #991b1b; color: #fecaca; border: 1px solid #ef4444;");
        break;
    case autosimx::core::PlannerStatus::Collision:
        safetyBadgeLabel_->setText("COLLISION");
        safetyBadgeLabel_->setStyleSheet("background-color: #7f1d1d; color: #ffffff; border: 1px solid #f87171;");
        break;
    case autosimx::core::PlannerStatus::DestinationReached:
        safetyBadgeLabel_->setText("REACHED");
        safetyBadgeLabel_->setStyleSheet("background-color: #065f46; color: #6ee7b7; border: 1px solid #10b981;");
        break;
    }

    const auto& s = engine_->vehicleState();
    const auto& m = engine_->metrics().summary();
    const QString goalStr = engine_->activeRoute().found
        ? QString("%1m").arg(engine_->distanceToGoal(), 5, 'f', 1)
        : QString(" -- ");

    telemetryLabel_->setText(
        QString("t:%1s (%2x) | x:%3m y:%4m | v:%5m/s | hdg:%6° | str:%7° | dist:%8m | goal:%9 | AEB:%10 | Col:%11")
            .arg(engine_->simulationTime(), 5, 'f', 1)
            .arg(engine_->speedMultiplier(), 4, 'f', 2)
            .arg(s.x, 6, 'f', 1)
            .arg(s.y, 6, 'f', 1)
            .arg(s.speed, 5, 'f', 2)
            .arg(qRadiansToDegrees(s.heading), 5, 'f', 1)
            .arg(qRadiansToDegrees(s.steeringAngle), 5, 'f', 1)
            .arg(m.totalDistance, 5, 'f', 1)
            .arg(goalStr)
            .arg(engine_->emergencyBrakeCount())
            .arg(engine_->collisionCount())
    );
}

} // namespace autosimx::ui
