#include "ScenarioPanel.h"

#include "autosimx/scenario/ScenarioLoader.hpp"

#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace autosimx::ui {

ScenarioPanel::ScenarioPanel(const QString& scenariosDir, QWidget* parent)
    : QWidget(parent) {
    auto* outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);

    auto* group = new QGroupBox("Scenarios", this);
    auto* layout = new QVBoxLayout(group);
    layout->setContentsMargins(10, 12, 10, 10);
    layout->setSpacing(8);

    scenarioCombo_ = new QComboBox(group);
    scenarioCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(6);
    loadButton_ = new QPushButton("Load Scenario", group);
    loadButton_->setObjectName("PrimaryButton");
    browseButton_ = new QPushButton("Browse...", group);
    btnRow->addWidget(loadButton_, 1);
    btnRow->addWidget(browseButton_);

    statusLabel_ = new QLabel("Select a scenario JSON and click Load.", group);
    statusLabel_->setWordWrap(true);
    statusLabel_->setStyleSheet("color: #94a3b8; font-weight: 500; font-size: 11px;");

    connect(loadButton_, &QPushButton::clicked, this, &ScenarioPanel::onLoadClicked);
    connect(browseButton_, &QPushButton::clicked, this, &ScenarioPanel::onBrowseClicked);

    layout->addWidget(scenarioCombo_);
    layout->addLayout(btnRow);
    layout->addWidget(statusLabel_);

    outerLayout->addWidget(group);
    refreshScenarios(scenariosDir);
}

void ScenarioPanel::refreshScenarios(const QString& scenariosDir) {
    scenarioCombo_->clear();
    const auto paths = autosimx::scenario::ScenarioLoader::discoverScenarios(scenariosDir.toStdString());
    for (const auto& path : paths) {
        const QString qPath = QString::fromStdString(path);
        const QFileInfo info(qPath);
        scenarioCombo_->addItem(info.fileName(), qPath);
    }
    loadButton_->setEnabled(scenarioCombo_->count() > 0);
    if (scenarioCombo_->count() == 0) {
        setStatusMessage("No scenario JSON files found in assets/scenarios.", true);
    }
}

bool ScenarioPanel::selectScenarioByFilename(const QString& filename) {
    const int idx = scenarioCombo_->findText(filename);
    if (idx < 0) {
        return false;
    }
    scenarioCombo_->setCurrentIndex(idx);
    return true;
}

void ScenarioPanel::setStatusMessage(const QString& message, bool isError) {
    statusLabel_->setText(message);
    statusLabel_->setStyleSheet(
        isError
            ? "color: #fca5a5; font-weight: 600; font-size: 11px;"
            : "color: #94a3b8; font-weight: 500; font-size: 11px;"
    );
}

QString ScenarioPanel::selectedScenarioPath() const {
    if (scenarioCombo_->currentIndex() < 0) {
        return {};
    }
    return scenarioCombo_->currentData().toString();
}

void ScenarioPanel::onLoadClicked() {
    const QString path = selectedScenarioPath();
    if (!path.isEmpty()) {
        emit loadScenarioRequested(path);
    }
}

void ScenarioPanel::onBrowseClicked() {
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        "Open Scenario JSON",
        QString(),
        "JSON Scenarios (*.json);;All Files (*)"
    );
    if (!filePath.isEmpty()) {
        emit loadScenarioRequested(filePath);
    }
}

} // namespace autosimx::ui
