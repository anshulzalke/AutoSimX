#include "TelemetryPanel.h"

#include <QAbstractItemView>
#include <QColor>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QtMath>

#include <unordered_map>

namespace autosimx::ui {

TelemetryPanel::TelemetryPanel(QWidget* parent)
    : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    auto* group = new QGroupBox("Live Telemetry", this);
    auto* outer = new QVBoxLayout(group);
    outer->setContentsMargins(10, 12, 10, 10);
    outer->setSpacing(8);

    auto* grid = new QGridLayout();
    grid->setSpacing(6);

    statusValue_   = makeCard("PLANNER STATUS", group, grid, 0, 0);
    clockValue_    = makeCard("SIM CLOCK",      group, grid, 0, 1);
    speedValue_    = makeCard("SPEED",          group, grid, 1, 0);
    goalDistValue_ = makeCard("GOAL DIST",      group, grid, 1, 1);
    posValue_      = makeCard("POSITION (X, Y)",group, grid, 2, 0);
    headingValue_  = makeCard("HEADING",        group, grid, 2, 1);
    steerValue_    = makeCard("STEER ANGLE",    group, grid, 3, 0);
    trafficValue_  = makeCard("HITS / TRAFFIC", group, grid, 3, 1);

    scenarioValue_ = new QLabel("Scenario: Free Drive (Default Network)", group);
    scenarioValue_->setWordWrap(true);
    scenarioValue_->setStyleSheet("color: #94a3b8; font-size: 11px; font-weight: 500;");

    outer->addLayout(grid);
    outer->addWidget(scenarioValue_);
    root->addWidget(group);

    // Multi-Vehicle Monitor Table
    auto* monitorGroup = new QGroupBox("Multi-Vehicle Monitor (Click to Highlight)", this);
    auto* monitorLayout = new QVBoxLayout(monitorGroup);
    monitorLayout->setContentsMargins(8, 12, 8, 8);

    monitorTable_ = new QTableWidget(0, 6, monitorGroup);
    monitorTable_->setHorizontalHeaderLabels({"ID", "Role", "v", "Pos", "Lnk", "Signal / Action"});
    monitorTable_->verticalHeader()->setVisible(false);
    monitorTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    monitorTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    monitorTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    monitorTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    monitorTable_->setMinimumHeight(150);
    monitorTable_->setMaximumHeight(215);
    monitorTable_->setStyleSheet(
        "QTableWidget { background-color: #0b1120; color: #e2e8f0; gridline-color: #1e293b; "
        "font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 10px; border: 1px solid #1e293b; }"
        "QHeaderView::section { background-color: #111827; color: #94a3b8; border: 1px solid #1e293b; padding: 3px; }"
        "QTableWidget::item:selected { background-color: #1e3a8a; color: #fde68a; }"
    );

    connect(monitorTable_, &QTableWidget::cellClicked, this, [this](int row, int /*col*/) {
        if (auto* item = monitorTable_->item(row, 0)) {
            emit vehicleSelected(item->text());
        }
    });

    monitorLayout->addWidget(monitorTable_);
    root->addWidget(monitorGroup);
}

QLabel* TelemetryPanel::makeCard(const QString& title, QWidget* parent, QGridLayout* grid, int row, int col) {
    auto* card = new QFrame(parent);
    card->setStyleSheet(
        "QFrame { background-color: #111827; border: 1px solid #1e293b; border-radius: 6px; }"
    );
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(8, 6, 8, 6);
    cardLayout->setSpacing(2);

    auto* titleLbl = new QLabel(title, card);
    titleLbl->setStyleSheet("color: #64748b; font-size: 10px; font-weight: 700; border: none;");
    auto* valLbl = new QLabel("--", card);
    valLbl->setStyleSheet(
        "color: #f8fafc; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 12px; font-weight: 700; border: none;"
    );

    cardLayout->addWidget(titleLbl);
    cardLayout->addWidget(valLbl);
    grid->addWidget(card, row, col);
    return valLbl;
}

void TelemetryPanel::updateFromEngine(const autosimx::core::SimulationEngine& engine) {
    QString statusStr = "NO ROUTE";
    QString statusColor = "#94a3b8";

    switch (engine.plannerStatus()) {
    case autosimx::core::PlannerStatus::NoRoute:
        statusStr = "NO ROUTE"; statusColor = "#94a3b8"; break;
    case autosimx::core::PlannerStatus::FollowingPath:
        statusStr = "FOLLOWING"; statusColor = "#38bdf8"; break;
    case autosimx::core::PlannerStatus::AvoidingObstacle:
        statusStr = "AVOIDING"; statusColor = "#a3e635"; break;
    case autosimx::core::PlannerStatus::SafeStop:
        statusStr = "SAFE STOP"; statusColor = "#fb923c"; break;
    case autosimx::core::PlannerStatus::EmergencyBrake:
        statusStr = "AEB STOP"; statusColor = "#f87171"; break;
    case autosimx::core::PlannerStatus::Collision:
        statusStr = "COLLISION"; statusColor = "#ef4444"; break;
    case autosimx::core::PlannerStatus::DestinationReached:
        statusStr = "REACHED"; statusColor = "#34d399"; break;
    }

    statusValue_->setText(statusStr);
    statusValue_->setStyleSheet(
        QString("color: %1; font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 12px; font-weight: 700; border: none;")
            .arg(statusColor)
    );

    clockValue_->setText(QString("%1 s (%2)").arg(engine.simulationTime(), 0, 'f', 2).arg(engine.stepCount()));

    const auto& s = engine.vehicleState();
    speedValue_->setText(QString("%1 m/s (%2 km/h)")
                             .arg(s.speed, 0, 'f', 2)
                             .arg(s.speed * 3.6, 0, 'f', 1));
    posValue_->setText(QString("%1, %2 m").arg(s.x, 0, 'f', 1).arg(s.y, 0, 'f', 1));
    headingValue_->setText(QString("%1° (%2 rad)")
                               .arg(qRadiansToDegrees(s.heading), 0, 'f', 1)
                               .arg(s.heading, 0, 'f', 2));
    steerValue_->setText(QString("%1° (%2 rad)")
                             .arg(qRadiansToDegrees(s.steeringAngle), 0, 'f', 1)
                             .arg(s.steeringAngle, 0, 'f', 2));

    goalDistValue_->setText(
        engine.activeRoute().found
            ? QString("%1 m").arg(engine.distanceToGoal(), 0, 'f', 2)
            : QString("--")
    );

    const auto& links = engine.monitoringLinks();
    trafficValue_->setText(
        QString("%1 links / %2 TV")
            .arg(links.size())
            .arg(engine.trafficVehicles().size())
    );

    if (engine.loadedScenario().has_value()) {
        const auto& sc = *engine.loadedScenario();
        scenarioValue_->setText(
            QString("Scenario: %1 (seed %2)").arg(QString::fromStdString(sc.name)).arg(sc.seed)
        );
    } else {
        scenarioValue_->setText("Scenario: Free Drive (Default Network)");
    }

    // Populate Multi-Vehicle Monitor table
    const auto egos = engine.monitoredEgos();
    const auto& traffic = engine.trafficVehicles();
    const int totalRows = static_cast<int>(egos.size() + traffic.size());

    std::unordered_map<std::size_t, int> egoLinkCounts;
    std::unordered_map<std::uint64_t, int> tvLinkCounts;
    for (const auto& l : links) {
        ++egoLinkCounts[l.egoIndex];
        ++tvLinkCounts[l.targetTrafficId];
    }

    QString previouslySelected;
    if (monitorTable_->currentRow() >= 0) {
        if (auto* selItem = monitorTable_->item(monitorTable_->currentRow(), 0)) {
            previouslySelected = selItem->text();
        }
    }

    monitorTable_->blockSignals(true);
    monitorTable_->setRowCount(totalRows);

    const auto signalColor = [](autosimx::coordination::V2VSignal sig) -> QColor {
        switch (sig) {
        case autosimx::coordination::V2VSignal::Proceed:      return QColor("#4ade80");
        case autosimx::coordination::V2VSignal::Turning:      return QColor("#86efac");
        case autosimx::coordination::V2VSignal::Yielding:     return QColor("#facc15");
        case autosimx::coordination::V2VSignal::Stopping:     return QColor("#f87171");
        case autosimx::coordination::V2VSignal::ChangingPath: return QColor("#22d3ee");
        }
        return QColor("#94a3b8");
    };

    const auto setRow = [&](int row,
                            const QString& id,
                            const QString& role,
                            double speed,
                            double px,
                            double py,
                            int linkCnt,
                            autosimx::coordination::V2VSignal v2vSig,
                            const QColor& idColor) {
        auto* c0 = new QTableWidgetItem(id);
        c0->setForeground(idColor);
        auto* c1 = new QTableWidgetItem(role);
        auto* c2 = new QTableWidgetItem(QString::number(speed, 'f', 1));
        auto* c3 = new QTableWidgetItem(QString("%1,%2").arg(px, 0, 'f', 0).arg(py, 0, 'f', 0));
        auto* c4 = new QTableWidgetItem(QString::number(linkCnt));
        auto* c5 = new QTableWidgetItem(
            QString::fromStdString(autosimx::coordination::V2VCoordinator::signalToString(v2vSig))
        );
        c5->setForeground(signalColor(v2vSig));
        c2->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        c4->setTextAlignment(Qt::AlignCenter);
        c5->setTextAlignment(Qt::AlignCenter);

        monitorTable_->setItem(row, 0, c0);
        monitorTable_->setItem(row, 1, c1);
        monitorTable_->setItem(row, 2, c2);
        monitorTable_->setItem(row, 3, c3);
        monitorTable_->setItem(row, 4, c4);
        monitorTable_->setItem(row, 5, c5);
        if (!previouslySelected.isEmpty() && id == previouslySelected) {
            monitorTable_->selectRow(row);
        }
    };

    int row = 0;
    for (const auto& ego : egos) {
        const QColor col = (ego.egoIndex == 0) ? QColor("#f87171") : QColor("#60a5fa");
        setRow(row++,
               QString::fromStdString(ego.label),
               ego.egoIndex == 0 ? "Ego-R" : "Ego-B",
               ego.state.speed,
               ego.state.x,
               ego.state.y,
               egoLinkCounts[ego.egoIndex],
               ego.v2vSignal,
               col);
    }
    for (const auto& tv : traffic) {
        const QString lbl = QString::fromStdString(
            tv.config().label.empty() ? ("Traffic-" + std::to_string(tv.id())) : tv.config().label
        );
        const auto v2vMsg = engine.v2vMessageFor(lbl.toStdString());
        const auto sig = v2vMsg.has_value()
            ? v2vMsg->signal
            : autosimx::coordination::V2VSignal::Proceed;
        setRow(row++,
               lbl,
               "Traffic",
               tv.state().speed,
               tv.state().x,
               tv.state().y,
               tvLinkCounts[tv.id()],
               sig,
               QColor("#4ade80"));
    }

    monitorTable_->blockSignals(false);
}

} // namespace autosimx::ui
