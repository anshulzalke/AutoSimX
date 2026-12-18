#pragma once

#include "autosimx/core/SimulationEngine.hpp"

#include <QWidget>

class QGridLayout;
class QLabel;
class QTableWidget;

namespace autosimx::ui {

/**
 * @brief Live telemetry card grid and Multi-Vehicle Monitor table.
 */
class TelemetryPanel : public QWidget {
    Q_OBJECT

public:
    explicit TelemetryPanel(QWidget* parent = nullptr);

    void updateFromEngine(const autosimx::core::SimulationEngine& engine);

signals:
    void vehicleSelected(const QString& vehicleLabel);

private:
    QLabel* makeCard(const QString& title, QWidget* parent, QGridLayout* grid, int row, int col);

    QLabel* statusValue_{nullptr};
    QLabel* clockValue_{nullptr};
    QLabel* speedValue_{nullptr};
    QLabel* posValue_{nullptr};
    QLabel* headingValue_{nullptr};
    QLabel* steerValue_{nullptr};
    QLabel* goalDistValue_{nullptr};
    QLabel* trafficValue_{nullptr};
    QLabel* scenarioValue_{nullptr};
    QTableWidget* monitorTable_{nullptr};
};

} // namespace autosimx::ui
