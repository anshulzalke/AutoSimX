#pragma once

#include "autosimx/perception/VirtualSensor.hpp"
#include "autosimx/traffic/TrafficVehicle.hpp"
#include "autosimx/vehicle/VehicleState.hpp"
#include "autosimx/world/RoadGraph.hpp"
#include "autosimx/world/StaticObstacle.hpp"
#include "autosimx/world/TrafficLight.hpp"

#include <QGraphicsItem>
#include <QGraphicsView>
#include <QList>
#include <QSet>

#include <optional>
#include <vector>

class QGraphicsEllipseItem;
class QGraphicsLineItem;
class QGraphicsPathItem;
class QGraphicsPolygonItem;
class QGraphicsScene;
class QKeyEvent;
class QPainter;
class QWheelEvent;

namespace autosimx::ui {

/**
 * @brief Top-down 2D QGraphicsView rendering the road network, static obstacles,
 *        simulated FOV sensor rays/hits, global A* path, local DWA trajectory, and ego vehicle.
 */
class SimulationView : public QGraphicsView {
    Q_OBJECT

public:
    explicit SimulationView(QWidget* parent = nullptr);

    void setVehicleDimensions(double lengthMeters, double widthMeters, double wheelbaseMeters);
    void setRoadGraph(const autosimx::world::RoadGraph& graph);
    void setStaticObstacles(const std::vector<autosimx::world::StaticObstacle>& obstacles);
    void setTrafficLights(const std::vector<autosimx::world::TrafficLight>& lights);
    void setTrafficVehicles(const std::vector<autosimx::traffic::TrafficVehicle>& vehicles);
    void setSensorScan(const autosimx::perception::SensorScan& scan);
    void setPlannedRoute(const std::vector<autosimx::world::Vec2>& waypoints,
                         const std::optional<autosimx::world::Vec2>& lookAhead);
    void setLocalTrajectory(const std::vector<autosimx::world::Vec2>& trajectory);
    void updateVehicleState(const autosimx::vehicle::VehicleState& state, bool braking);
    void setFollowVehicle(bool follow);

    [[nodiscard]] autosimx::vehicle::ControlCommand currentControlCommand(double maxSteeringAngle) const noexcept;

signals:
    void pauseToggled();
    void resetRequested();

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void drawForeground(QPainter* painter, const QRectF& rect) override;

private:
    class VehicleGraphicsItem;

    void clearRoadItems();
    void clearObstacleItems();
    void clearTrafficLightItems();
    void clearTrafficVehicleItems();
    void clearSensorHitItems();
    void clearPressedKeys();

    QGraphicsScene* scene_{nullptr};
    VehicleGraphicsItem* vehicleItem_{nullptr};

    QList<QGraphicsItem*> roadItems_;
    QList<QGraphicsItem*> obstacleItems_;
    QList<QGraphicsItem*> trafficLightItems_;
    QList<QGraphicsItem*> trafficVehicleItems_;
    QList<QGraphicsItem*> sensorHitItems_;

    QGraphicsPolygonItem* sensorFovPoly_{nullptr};
    QGraphicsPathItem* routeOutlineItem_{nullptr};
    QGraphicsPathItem* routeLineItem_{nullptr};
    QGraphicsPathItem* localTrajectoryItem_{nullptr};
    QGraphicsEllipseItem* routeStartMarker_{nullptr};
    QGraphicsEllipseItem* routeGoalMarker_{nullptr};
    QGraphicsEllipseItem* lookAheadMarker_{nullptr};
    QGraphicsLineItem* lookAheadTether_{nullptr};

    QSet<int> pressedKeys_;
    bool followVehicle_{true};
    double zoomScale_{8.5}; // pixels per meter
};

} // namespace autosimx::ui
