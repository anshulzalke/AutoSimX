#include "AnalyticsPanel.h"

#include "autosimx/analytics/AIStateExporter.hpp"

#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace autosimx::ui {

TimeSeriesChartWidget::TimeSeriesChartWidget(QString title, QString unit, QColor lineColor, QWidget* parent)
    : QWidget(parent),
      title_(std::move(title)),
      unit_(std::move(unit)),
      lineColor_(std::move(lineColor)) {
    setMinimumHeight(118);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
}

void TimeSeriesChartWidget::setSeries(std::vector<double> times, std::vector<double> values, double minYFloor) {
    times_ = std::move(times);
    values_ = std::move(values);
    minYFloor_ = std::max(0.1, minYFloor);
    update();
}

void TimeSeriesChartWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF fullRect = rect().adjusted(1, 1, -1, -1);
    painter.setPen(QPen(QColor("#1e293b"), 1.0));
    painter.setBrush(QColor("#0b1120"));
    painter.drawRoundedRect(fullRect, 6.0, 6.0);

    const QRectF plotRect = fullRect.adjusted(34.0, 22.0, -10.0, -14.0);

    // Header title and latest value
    painter.setPen(QColor("#cbd5e1"));
    QFont titleFont = painter.font();
    titleFont.setPointSize(10);
    titleFont.setWeight(QFont::Bold);
    painter.setFont(titleFont);
    painter.drawText(QRectF(fullRect.left() + 8.0, fullRect.top() + 3.0, fullRect.width() * 0.6, 16.0),
                     Qt::AlignLeft | Qt::AlignVCenter, title_);

    const double latestVal = values_.empty() ? 0.0 : values_.back();
    painter.setPen(lineColor_);
    painter.drawText(QRectF(fullRect.left(), fullRect.top() + 3.0, fullRect.width() - 8.0, 16.0),
                     Qt::AlignRight | Qt::AlignVCenter,
                     QString("%1 %2").arg(latestVal, 0, 'f', 2).arg(unit_));

    if (plotRect.width() <= 10.0 || plotRect.height() <= 10.0) {
        return;
    }

    double maxY = minYFloor_;
    for (double v : values_) {
        maxY = std::max(maxY, v * 1.15);
    }

    // Horizontal grid lines & Y ticks
    QFont axisFont = painter.font();
    axisFont.setPointSize(9);
    axisFont.setWeight(QFont::Normal);
    painter.setFont(axisFont);

    for (int i = 0; i <= 2; ++i) {
        const double frac = static_cast<double>(i) / 2.0;
        const double y = plotRect.bottom() - frac * plotRect.height();
        painter.setPen(QPen(QColor("#1e293b"), 1.0, Qt::DashLine));
        painter.drawLine(QPointF(plotRect.left(), y), QPointF(plotRect.right(), y));

        painter.setPen(QColor("#64748b"));
        painter.drawText(QRectF(fullRect.left() + 2.0, y - 7.0, 30.0, 14.0),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QString::number(frac * maxY, 'f', 1));
    }

    if (values_.size() < 2 || times_.size() != values_.size()) {
        painter.setPen(QColor("#475569"));
        painter.drawText(plotRect, Qt::AlignCenter, "Waiting for samples...");
        return;
    }

    const double minT = times_.front();
    const double maxT = std::max(times_.back(), minT + 1.0);
    const double spanT = maxT - minT;

    QPainterPath linePath;
    QPainterPath fillPath;
    for (std::size_t i = 0; i < values_.size(); ++i) {
        const double xFrac = (times_[i] - minT) / spanT;
        const double yFrac = std::clamp(values_[i] / maxY, 0.0, 1.0);
        const QPointF pt(plotRect.left() + xFrac * plotRect.width(),
                         plotRect.bottom() - yFrac * plotRect.height());
        if (i == 0) {
            linePath.moveTo(pt);
            fillPath.moveTo(QPointF(pt.x(), plotRect.bottom()));
            fillPath.lineTo(pt);
        } else {
            linePath.lineTo(pt);
            fillPath.lineTo(pt);
        }
    }
    fillPath.lineTo(QPointF(plotRect.right(), plotRect.bottom()));
    fillPath.closeSubpath();

    QColor fillTop = lineColor_;
    fillTop.setAlpha(65);
    QColor fillBot = lineColor_;
    fillBot.setAlpha(5);
    QLinearGradient grad(plotRect.topLeft(), plotRect.bottomLeft());
    grad.setColorAt(0.0, fillTop);
    grad.setColorAt(1.0, fillBot);

    painter.setPen(Qt::NoPen);
    painter.setBrush(grad);
    painter.drawPath(fillPath);

    painter.setPen(QPen(lineColor_, 1.8));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(linePath);
}

AnalyticsPanel::AnalyticsPanel(QWidget* parent)
    : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    auto* group = new QGroupBox("Analytics & Live Charts", this);
    auto* layout = new QVBoxLayout(group);
    layout->setContentsMargins(10, 12, 10, 10);
    layout->setSpacing(8);

    auto* summaryGrid = new QGridLayout();
    summaryGrid->setSpacing(4);

    const auto addRow = [&](int row, const QString& name) {
        auto* k = new QLabel(name, group);
        k->setStyleSheet("color: #94a3b8; font-size: 11px; font-weight: 600;");
        auto* v = new QLabel("--", group);
        v->setStyleSheet("color: #f8fafc; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; font-weight: 600;");
        v->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        summaryGrid->addWidget(k, row, 0);
        summaryGrid->addWidget(v, row, 1);
        return v;
    };

    distLabel_         = addRow(0, "Travel Distance:");
    avgMaxSpeedLabel_  = addRow(1, "Avg / Max Speed:");
    trackingErrLabel_  = addRow(2, "Avg / Max CTE:");
    planTimeLabel_     = addRow(3, "Route Plan Time:");
    stepPerfLabel_     = addRow(4, "Step Time / Rate:");
    safetyCountsLabel_ = addRow(5, "AEB / Collisions:");
    reachedLabel_      = addRow(6, "Goal Reached:");
    riskScoreLabel_    = addRow(7, "AI Safety Score:");
    aiRecordingLabel_  = addRow(8, "AI Data Log:");

    speedChart_ = new TimeSeriesChartWidget("Speed", "m/s", QColor("#38bdf8"), group);
    errorChart_ = new TimeSeriesChartWidget("Path Tracking Error", "m", QColor("#f59e0b"), group);

    exportCsvBtn_ = new QPushButton("Export CSV Report...", group);
    exportCsvBtn_->setObjectName("PrimaryButton");
    connect(exportCsvBtn_, &QPushButton::clicked, this, &AnalyticsPanel::exportCsvRequested);

    layout->addLayout(summaryGrid);
    layout->addWidget(speedChart_);
    layout->addWidget(errorChart_);
    layout->addWidget(exportCsvBtn_);

    root->addWidget(group);
}

void AnalyticsPanel::updateFromEngine(const autosimx::core::SimulationEngine& engine) {
    const auto& collector = engine.metrics();
    const auto& m = collector.summary();

    distLabel_->setText(QString("%1 m").arg(m.totalDistance, 0, 'f', 2));
    avgMaxSpeedLabel_->setText(QString("%1 / %2 m/s").arg(m.averageSpeed, 0, 'f', 2).arg(m.maxSpeed, 0, 'f', 2));
    trackingErrLabel_->setText(QString("%1 / %2 m").arg(m.averageTrackingError, 0, 'f', 2).arg(m.maxTrackingError, 0, 'f', 2));
    planTimeLabel_->setText(QString("%1 ms").arg(m.routePlanningTimeMs, 0, 'f', 3));
    stepPerfLabel_->setText(QString("%1 ms (%2 Hz)").arg(m.averageStepTimeMs, 0, 'f', 3).arg(m.effectiveUpdateHz, 0, 'f', 0));
    safetyCountsLabel_->setText(QString("%1 / %2").arg(m.emergencyBrakeCount).arg(m.collisionCount));
    reachedLabel_->setText(m.destinationReached ? "YES" : "NO");
    reachedLabel_->setStyleSheet(
        m.destinationReached
            ? "color: #34d399; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; font-weight: 700;"
            : "color: #94a3b8; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; font-weight: 600;"
    );

    const auto risk = autosimx::analytics::AIStateExporter::evaluateRisk(engine);
    riskScoreLabel_->setText(
        QString("%1 / 100 (%2)").arg(risk.safetyScore, 0, 'f', 1).arg(QString::fromStdString(risk.riskLevel))
    );
    QString riskColor = "#34d399";
    if (risk.safetyScore < 30.0) {
        riskColor = "#ef4444";
    } else if (risk.safetyScore < 55.0) {
        riskColor = "#fb923c";
    } else if (risk.safetyScore < 80.0) {
        riskColor = "#fde68a";
    }
    riskScoreLabel_->setStyleSheet(
        QString("color: %1; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; font-weight: 700;")
            .arg(riskColor)
    );

    const std::size_t rows = collector.recordedVehicleRowCount();
    aiRecordingLabel_->setText(
        QString("%1: %2 rows")
            .arg(engine.isPaused() ? "Paused" : "Recording")
            .arg(rows)
    );
    aiRecordingLabel_->setStyleSheet(
        engine.isPaused()
            ? "color: #94a3b8; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; font-weight: 600;"
            : "color: #38bdf8; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; font-weight: 700;"
    );

    const auto& hist = collector.history();
    // Show recent sliding window up to 400 samples for smooth, fast rendering
    constexpr std::size_t kMaxPlotPoints = 400;
    const std::size_t count = std::min(hist.size(), kMaxPlotPoints);
    const std::size_t startIdx = hist.size() - count;

    std::vector<double> times;
    std::vector<double> speeds;
    std::vector<double> errors;
    times.reserve(count);
    speeds.reserve(count);
    errors.reserve(count);

    for (std::size_t i = startIdx; i < hist.size(); ++i) {
        times.push_back(hist[i].time);
        speeds.push_back(hist[i].speed);
        errors.push_back(hist[i].trackingError);
    }

    speedChart_->setSeries(times, std::move(speeds), 5.0);
    errorChart_->setSeries(std::move(times), std::move(errors), 1.0);
}

} // namespace autosimx::ui
