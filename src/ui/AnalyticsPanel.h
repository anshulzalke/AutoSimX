#pragma once

#include "autosimx/analytics/MetricsCollector.hpp"
#include "autosimx/core/SimulationEngine.hpp"

#include <QColor>
#include <QString>
#include <QWidget>

#include <vector>

class QLabel;
class QPushButton;

namespace autosimx::ui {

/**
 * @brief Lightweight custom QPainter real-time line chart widget (no QtCharts dependency).
 */
class TimeSeriesChartWidget : public QWidget {
    Q_OBJECT

public:
    TimeSeriesChartWidget(QString title, QString unit, QColor lineColor, QWidget* parent = nullptr);

    void setSeries(std::vector<double> times, std::vector<double> values, double minYFloor = 1.0);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString title_;
    QString unit_;
    QColor lineColor_;
    std::vector<double> times_;
    std::vector<double> values_;
    double minYFloor_{1.0};
};

/**
 * @brief Right-dock analytics panel displaying live summary KPIs, Speed & Tracking Error charts,
 *        and CSV report export.
 */
class AnalyticsPanel : public QWidget {
    Q_OBJECT

public:
    explicit AnalyticsPanel(QWidget* parent = nullptr);

    void updateFromEngine(const autosimx::core::SimulationEngine& engine);

signals:
    void exportCsvRequested();

private:
    QLabel* distLabel_{nullptr};
    QLabel* avgMaxSpeedLabel_{nullptr};
    QLabel* planTimeLabel_{nullptr};
    QLabel* trackingErrLabel_{nullptr};
    QLabel* stepPerfLabel_{nullptr};
    QLabel* safetyCountsLabel_{nullptr};
    QLabel* reachedLabel_{nullptr};
    QLabel* riskScoreLabel_{nullptr};
    QLabel* aiRecordingLabel_{nullptr};

    TimeSeriesChartWidget* speedChart_{nullptr};
    TimeSeriesChartWidget* errorChart_{nullptr};
    QPushButton* exportCsvBtn_{nullptr};
};

} // namespace autosimx::ui
