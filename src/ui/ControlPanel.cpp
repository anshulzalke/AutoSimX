#include "ControlPanel.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

namespace autosimx::ui {

ControlPanel::ControlPanel(QWidget* parent)
    : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(10);

    // 1. Execution & Speed Multiplier
    auto* execGroup = new QGroupBox("Simulation Control", this);
    auto* execLayout = new QVBoxLayout(execGroup);
    execLayout->setContentsMargins(10, 12, 10, 10);
    execLayout->setSpacing(8);

    auto* btnGrid = new QGridLayout();
    btnGrid->setSpacing(6);
    startBtn_  = new QPushButton("Start", execGroup);
    pauseBtn_  = new QPushButton("Pause", execGroup);
    resumeBtn_ = new QPushButton("Resume", execGroup);
    resetBtn_  = new QPushButton("Reset", execGroup);
    btnGrid->addWidget(startBtn_,  0, 0);
    btnGrid->addWidget(pauseBtn_,  0, 1);
    btnGrid->addWidget(resumeBtn_, 1, 0);
    btnGrid->addWidget(resetBtn_,  1, 1);

    auto* speedHeader = new QHBoxLayout();
    auto* speedTitle = new QLabel("Sim Speed:", execGroup);
    speedValueLabel_ = new QLabel("1.00x", execGroup);
    speedValueLabel_->setStyleSheet("color: #38bdf8; font-weight: 700;");
    speedHeader->addWidget(speedTitle);
    speedHeader->addStretch(1);
    speedHeader->addWidget(speedValueLabel_);

    speedSlider_ = new QSlider(Qt::Horizontal, execGroup);
    speedSlider_->setRange(25, 400);
    speedSlider_->setSingleStep(25);
    speedSlider_->setPageStep(25);
    speedSlider_->setValue(100);

    execLayout->addLayout(btnGrid);
    execLayout->addLayout(speedHeader);
    execLayout->addWidget(speedSlider_);

    // 2. Driving Mode & Route Planner
    auto* navGroup = new QGroupBox("Navigation & Mode", this);
    auto* navLayout = new QVBoxLayout(navGroup);
    navLayout->setContentsMargins(10, 12, 10, 10);
    navLayout->setSpacing(8);

    auto* modeRow = new QHBoxLayout();
    modeRow->setSpacing(6);
    manualBtn_ = new QPushButton("Manual", navGroup);
    autoBtn_   = new QPushButton("Autonomous", navGroup);
    manualBtn_->setCheckable(true);
    autoBtn_->setCheckable(true);
    manualBtn_->setChecked(true);
    auto* modeGroup = new QButtonGroup(this);
    modeGroup->setExclusive(true);
    modeGroup->addButton(manualBtn_);
    modeGroup->addButton(autoBtn_);
    modeRow->addWidget(manualBtn_, 1);
    modeRow->addWidget(autoBtn_, 1);

    auto* routeGrid = new QGridLayout();
    routeGrid->setSpacing(6);
    startNodeCombo_ = new QComboBox(navGroup);
    goalNodeCombo_  = new QComboBox(navGroup);
    routeGrid->addWidget(new QLabel("Start:", navGroup), 0, 0);
    routeGrid->addWidget(startNodeCombo_, 0, 1);
    routeGrid->addWidget(new QLabel("Dest:", navGroup), 1, 0);
    routeGrid->addWidget(goalNodeCombo_, 1, 1);
    routeGrid->setColumnStretch(1, 1);

    planGoBtn_ = new QPushButton("Plan & Go", navGroup);
    planGoBtn_->setObjectName("PrimaryButton");

    continuousLoopBtn_ = new QPushButton("Continuous Loop: ON", navGroup);
    continuousLoopBtn_->setCheckable(true);
    continuousLoopBtn_->setChecked(true);

    navLayout->addLayout(modeRow);
    navLayout->addLayout(routeGrid);
    navLayout->addWidget(planGoBtn_);
    navLayout->addWidget(continuousLoopBtn_);

    // 3. Safety & Obstacles
    auto* safetyGroup = new QGroupBox("Obstacles & Safety", this);
    auto* safetyLayout = new QVBoxLayout(safetyGroup);
    safetyLayout->setContentsMargins(10, 12, 10, 10);
    safetyLayout->setSpacing(8);

    obstacleCombo_ = new QComboBox(safetyGroup);
    obstacleCombo_->addItem("Obstacles: None", static_cast<int>(autosimx::world::ObstaclePreset::None));
    obstacleCombo_->addItem("Obstacles: Partial Blockage", static_cast<int>(autosimx::world::ObstaclePreset::PartialBlockage));
    obstacleCombo_->addItem("Obstacles: Blocked Road", static_cast<int>(autosimx::world::ObstaclePreset::BlockedRoad));

    aebBtn_ = new QPushButton("AEB Emergency Braking: ON", safetyGroup);
    aebBtn_->setCheckable(true);
    aebBtn_->setChecked(true);

    safetyLayout->addWidget(obstacleCombo_);
    safetyLayout->addWidget(aebBtn_);

    root->addWidget(execGroup);
    root->addWidget(navGroup);
    root->addWidget(safetyGroup);

    // Connections
    connect(startBtn_,  &QPushButton::clicked, this, &ControlPanel::startClicked);
    connect(pauseBtn_,  &QPushButton::clicked, this, &ControlPanel::pauseClicked);
    connect(resumeBtn_, &QPushButton::clicked, this, &ControlPanel::resumeClicked);
    connect(resetBtn_,  &QPushButton::clicked, this, &ControlPanel::resetClicked);

    connect(manualBtn_, &QPushButton::clicked, this, [this]() {
        emit modeSelected(autosimx::core::Mode::Manual);
    });
    connect(autoBtn_, &QPushButton::clicked, this, [this]() {
        emit modeSelected(autosimx::core::Mode::Autonomous);
    });

    connect(planGoBtn_, &QPushButton::clicked, this, [this]() {
        if (startNodeCombo_->count() == 0 || goalNodeCombo_->count() == 0) {
            return;
        }
        const auto sId = static_cast<autosimx::world::NodeId>(startNodeCombo_->currentData().toULongLong());
        const auto gId = static_cast<autosimx::world::NodeId>(goalNodeCombo_->currentData().toULongLong());
        emit planAndGoRequested(sId, gId);
    });

    connect(obstacleCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx < 0) return;
        const auto preset = static_cast<autosimx::world::ObstaclePreset>(obstacleCombo_->itemData(idx).toInt());
        emit obstaclePresetChanged(preset);
    });

    connect(aebBtn_, &QPushButton::toggled, this, [this](bool checked) {
        aebBtn_->setText(checked ? "AEB Emergency Braking: ON" : "AEB Emergency Braking: OFF");
        emit aebToggled(checked);
    });

    connect(continuousLoopBtn_, &QPushButton::toggled, this, [this](bool checked) {
        continuousLoopBtn_->setText(checked ? "Continuous Loop: ON" : "Continuous Loop: OFF");
        emit continuousLoopToggled(checked);
    });

    connect(speedSlider_, &QSlider::valueChanged, this, [this](int value) {
        const double mult = static_cast<double>(value) / 100.0;
        speedValueLabel_->setText(QString("%1x").arg(mult, 0, 'f', 2));
        emit speedMultiplierChanged(mult);
    });
}

void ControlPanel::populateNodes(const std::vector<autosimx::world::RoadNode>& nodes) {
    startNodeCombo_->clear();
    goalNodeCombo_->clear();
    for (const auto& node : nodes) {
        const QString text = QString::fromStdString(node.name);
        const QVariant idData = static_cast<qulonglong>(node.id);
        startNodeCombo_->addItem(text, idData);
        goalNodeCombo_->addItem(text, idData);
    }
    if (nodes.size() > 7) {
        startNodeCombo_->setCurrentIndex(1);
        goalNodeCombo_->setCurrentIndex(7);
    } else if (nodes.size() >= 2) {
        startNodeCombo_->setCurrentIndex(0);
        goalNodeCombo_->setCurrentIndex(static_cast<int>(nodes.size() - 1));
    }
}

void ControlPanel::setSelectedNodes(autosimx::world::NodeId startId, autosimx::world::NodeId goalId) {
    const int sIdx = startNodeCombo_->findData(static_cast<qulonglong>(startId));
    const int gIdx = goalNodeCombo_->findData(static_cast<qulonglong>(goalId));
    if (sIdx >= 0) startNodeCombo_->setCurrentIndex(sIdx);
    if (gIdx >= 0) goalNodeCombo_->setCurrentIndex(gIdx);
}

void ControlPanel::syncState(autosimx::core::Mode mode,
                             bool paused,
                             bool hasRoute,
                             bool aebEnabled,
                             bool continuousLoop,
                             double speedMultiplier) {
    const bool isAuto = (mode == autosimx::core::Mode::Autonomous);
    manualBtn_->setChecked(!isAuto);
    autoBtn_->setChecked(isAuto);

    startBtn_->setEnabled(paused || (isAuto && !hasRoute));
    pauseBtn_->setEnabled(!paused);
    resumeBtn_->setEnabled(paused);

    aebBtn_->blockSignals(true);
    aebBtn_->setChecked(aebEnabled);
    aebBtn_->setText(aebEnabled ? "AEB Emergency Braking: ON" : "AEB Emergency Braking: OFF");
    aebBtn_->blockSignals(false);

    continuousLoopBtn_->blockSignals(true);
    continuousLoopBtn_->setChecked(continuousLoop);
    continuousLoopBtn_->setText(continuousLoop ? "Continuous Loop: ON" : "Continuous Loop: OFF");
    continuousLoopBtn_->blockSignals(false);

    const int sliderVal = static_cast<int>(speedMultiplier * 100.0 + 0.5);
    speedSlider_->blockSignals(true);
    speedSlider_->setValue(sliderVal);
    speedSlider_->blockSignals(false);
    speedValueLabel_->setText(QString("%1x").arg(speedMultiplier, 0, 'f', 2));
}

} // namespace autosimx::ui
