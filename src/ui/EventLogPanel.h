#pragma once

#include "autosimx/analytics/MetricsCollector.hpp"

#include <QWidget>

#include <cstdint>

class QListWidget;
class QPushButton;

namespace autosimx::ui {

/**
 * @brief Bottom dock event log viewer with severity color coding and incremental updates.
 */
class EventLogPanel : public QWidget {
    Q_OBJECT

public:
    explicit EventLogPanel(QWidget* parent = nullptr);

    void syncEvents(const std::deque<autosimx::analytics::EventLogEntry>& entries);
    void clearDisplay();

signals:
    void clearRequested();

private:
    QListWidget* listWidget_{nullptr};
    QPushButton* clearBtn_{nullptr};
    std::uint64_t lastSeenSequenceId_{0};
};

} // namespace autosimx::ui
