#pragma once

#include "autosimx/core/SimulationEngine.hpp"
#include "autosimx/traffic/TrafficVehicle.hpp"
#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/TrafficLight.hpp"

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPoint>
#include <QString>
#include <QVector3D>
#include <QVector4D>

#include <memory>
#include <vector>

class QMouseEvent;
class QResizeEvent;
class QWheelEvent;

namespace autosimx::ui {

/**
 * @brief Tilted top-down 3D OpenGL intersection visualizer using Qt6 QOpenGLWidget.
 */
class Simulation3DView : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
    Q_OBJECT

public:
    struct ScreenLabel {
        float x{0.0f};
        float y{0.0f};
        QString text{};
        QColor color{};
    };

    explicit Simulation3DView(QWidget* parent = nullptr);
    ~Simulation3DView() override;

    void updateSnapshot(const std::vector<autosimx::core::MonitoredEgoInfo>& egos,
                        const std::vector<autosimx::traffic::TrafficVehicle>& traffic,
                        const std::vector<autosimx::core::MonitoringLink>& links,
                        const std::vector<autosimx::world::StaticObstacle>& obstacles,
                        const std::vector<autosimx::world::TrafficLight>& lights);

    void setHighlightedVehicle(const QString& label);

public slots:
    void resetCamera();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void resizeEvent(QResizeEvent* event) override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct VertexPCN {
        float x, y, z;
        float nx, ny, nz;
    };

    void initUnitMeshes();
    void drawBox(const QMatrix4x4& mvp,
                 const QMatrix4x4& model,
                 const QVector4D& color,
                 bool lit = true);
    void drawShadowQuad(const QMatrix4x4& vp,
                        float cx, float cy,
                        float length, float width,
                        float headingRad,
                        float alpha = 0.32f);
    void drawVehicle(const QMatrix4x4& vp,
                     const autosimx::vehicle::VehicleState& state,
                     double length, double width,
                     const QVector4D& bodyColor,
                     bool highlighted);
    void drawEnvironment(const QMatrix4x4& vp);
    void drawStopWord(const QMatrix4x4& vp, float cx, float cy, float headingRad);
    void drawTrajectoryRibbon(const QMatrix4x4& vp,
                              const std::vector<autosimx::world::Vec2>& points,
                              const QVector4D& color);
    void drawMonitoringLinks(const QMatrix4x4& vp);
    void drawLineList(const QMatrix4x4& vp,
                      const std::vector<VertexPCN>& verts,
                      const QVector4D& color,
                      float lineWidth);

    std::unique_ptr<QOpenGLShaderProgram> shader_;
    QOpenGLVertexArrayObject cubeVao_;
    QOpenGLBuffer cubeVbo_{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject dynamicVao_;
    QOpenGLBuffer dynamicVbo_{QOpenGLBuffer::VertexBuffer};
    bool glReady_{false};

    // Camera state (tilted overhead perspective)
    float cameraYawDeg_{-38.0f};
    float cameraPitchDeg_{54.0f};
    float cameraDistance_{58.0f};
    QVector3D cameraTarget_{0.0f, 0.0f, 0.0f};
    QPoint lastMousePos_{};

    class LabelOverlayWidget;
    LabelOverlayWidget* labelOverlay_{nullptr};

    // Latest simulation snapshot
    std::vector<autosimx::core::MonitoredEgoInfo> egos_;
    std::vector<autosimx::traffic::TrafficVehicle> traffic_;
    std::vector<autosimx::core::MonitoringLink> links_;
    std::vector<autosimx::world::StaticObstacle> obstacles_;
    std::vector<autosimx::world::TrafficLight> lights_;
    QString highlightedLabel_{};
};

} // namespace autosimx::ui
