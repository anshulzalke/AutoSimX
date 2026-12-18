#pragma once

#include "autosimx/core/SimulationConfig.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/StaticObstacle.hpp"

#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

namespace autosimx::ui {

/**
 * @brief Left-dock control panel consolidating execution controls, speed multiplier,
 *        mode selection, global route planning, and obstacle/AEB toggles.
 */
class ControlPanel : public QWidget {
    Q_OBJECT

public:
    explicit ControlPanel(QWidget* parent = nullptr);

    void populateNodes(const std::vector<autosimx::world::RoadNode>& nodes);
    void setSelectedNodes(autosimx::world::NodeId startId, autosimx::world::NodeId goalId);
    void syncState(autosimx::core::Mode mode,
                   bool paused,
                   bool hasRoute,
                   bool aebEnabled,
                   bool continuousLoop,
                   double speedMultiplier);

signals:
    void startClicked();
    void pauseClicked();
    void resumeClicked();
    void resetClicked();
    void modeSelected(autosimx::core::Mode mode);
    void planAndGoRequested(autosimx::world::NodeId startId, autosimx::world::NodeId goalId);
    void obstaclePresetChanged(autosimx::world::ObstaclePreset preset);
    void aebToggled(bool enabled);
    void continuousLoopToggled(bool enabled);
    void speedMultiplierChanged(double multiplier);

private:
    QPushButton* startBtn_{nullptr};
    QPushButton* pauseBtn_{nullptr};
    QPushButton* resumeBtn_{nullptr};
    QPushButton* resetBtn_{nullptr};

    QSlider* speedSlider_{nullptr};
    QLabel* speedValueLabel_{nullptr};

    QPushButton* manualBtn_{nullptr};
    QPushButton* autoBtn_{nullptr};
    QComboBox* startNodeCombo_{nullptr};
    QComboBox* goalNodeCombo_{nullptr};
    QPushButton* planGoBtn_{nullptr};
    QPushButton* continuousLoopBtn_{nullptr};

    QComboBox* obstacleCombo_{nullptr};
    QPushButton* aebBtn_{nullptr};
};

} // namespace autosimx::ui
