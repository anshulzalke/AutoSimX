#include "EventLogPanel.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPushButton>
#include <QVBoxLayout>

namespace autosimx::ui {

EventLogPanel::EventLogPanel(QWidget* parent)
    : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 4, 6, 6);
    root->setSpacing(4);

    auto* header = new QHBoxLayout();
    auto* title = new QLabel("Live Simulation Event Log", this);
    title->setStyleSheet("color: #cbd5e1; font-weight: 700; font-size: 12px;");
    clearBtn_ = new QPushButton("Clear Log", this);
    clearBtn_->setMaximumWidth(95);
    connect(clearBtn_, &QPushButton::clicked, this, [this]() {
        clearDisplay();
        emit clearRequested();
    });

    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(clearBtn_);

    listWidget_ = new QListWidget(this);
    listWidget_->setAlternatingRowColors(false);
    listWidget_->setSelectionMode(QAbstractItemView::NoSelection);
    listWidget_->setStyleSheet(
        "QListWidget { background-color: #0b1120; border: 1px solid #1e293b; border-radius: 6px; "
        "font-family: \"Menlo\", \"SF Mono\", monospace; font-size: 11px; padding: 3px; }"
    );

    root->addLayout(header);
    root->addWidget(listWidget_, 1);
}

void EventLogPanel::syncEvents(const std::deque<autosimx::analytics::EventLogEntry>& entries) {
    if (entries.empty()) {
        if (listWidget_->count() > 0) {
            clearDisplay();
        }
        return;
    }

    // If a reset happened (sequence numbers restarted), clear existing list first
    if (entries.front().sequenceId > lastSeenSequenceId_ && lastSeenSequenceId_ > 0 &&
        entries.back().sequenceId < lastSeenSequenceId_) {
        clearDisplay();
    } else if (entries.back().sequenceId < lastSeenSequenceId_) {
        clearDisplay();
    }

    bool appended = false;
    for (const auto& entry : entries) {
        if (entry.sequenceId <= lastSeenSequenceId_) {
            continue;
        }

        QString sevTag = "INFO";
        QColor color("#93c5fd");
        switch (entry.severity) {
        case autosimx::analytics::EventSeverity::Info:
            sevTag = "INFO"; color = QColor("#93c5fd"); break;
        case autosimx::analytics::EventSeverity::Warning:
            sevTag = "WARN"; color = QColor("#fde68a"); break;
        case autosimx::analytics::EventSeverity::Critical:
            sevTag = "CRIT"; color = QColor("#fca5a5"); break;
        }

        const QString line = QString("[%1s] [%2] [%3] %4")
            .arg(entry.timestamp, 6, 'f', 2)
            .arg(sevTag, -4)
            .arg(QString::fromStdString(entry.source), -16)
            .arg(QString::fromStdString(entry.message));

        auto* item = new QListWidgetItem(line);
        item->setForeground(color);
        listWidget_->addItem(item);
        lastSeenSequenceId_ = entry.sequenceId;
        appended = true;
    }

    while (listWidget_->count() > 400) {
        delete listWidget_->takeItem(0);
    }

    if (appended) {
        listWidget_->scrollToBottom();
    }
}

void EventLogPanel::clearDisplay() {
    listWidget_->clear();
    lastSeenSequenceId_ = 0;
}

} // namespace autosimx::ui
