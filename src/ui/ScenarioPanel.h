#pragma once

#include <QString>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;

namespace autosimx::ui {

/**
 * @brief Compact scenario selector bar with discovery, Load, Browse, and inline error feedback.
 */
class ScenarioPanel : public QWidget {
    Q_OBJECT

public:
    explicit ScenarioPanel(const QString& scenariosDir, QWidget* parent = nullptr);

    void refreshScenarios(const QString& scenariosDir);
    bool selectScenarioByFilename(const QString& filename);
    void setStatusMessage(const QString& message, bool isError = false);
    [[nodiscard]] QString selectedScenarioPath() const;

signals:
    void loadScenarioRequested(const QString& filePath);

private slots:
    void onLoadClicked();
    void onBrowseClicked();

private:
    QComboBox* scenarioCombo_{nullptr};
    QPushButton* loadButton_{nullptr};
    QPushButton* browseButton_{nullptr};
    QLabel* statusLabel_{nullptr};
};

} // namespace autosimx::ui
