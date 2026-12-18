#include "SimulationView.h"

#include <QColor>
#include <QFont>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QStyleOptionGraphicsItem>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace autosimx::ui {

namespace {

inline QPointF worldToScene(const autosimx::world::Vec2& pt) {
    return QPointF(pt.x, -pt.y);
}

inline QPointF worldToScene(double x, double y) {
    return QPointF(x, -y);
}

} // namespace

/**
 * @brief Custom QGraphicsItem representing the autonomous ego vehicle in local meters.
 */
class SimulationView::VehicleGraphicsItem : public QGraphicsItem {
public:
    VehicleGraphicsItem(double length, double width, double wheelbase)
        : length_(length), width_(width), wheelbase_(wheelbase) {
        setZValue(25.0);
    }

    void setDimensions(double length, double width, double wheelbase) {
        prepareGeometryChange();
        length_ = length;
        width_ = width;
        wheelbase_ = wheelbase;
        update();
    }

    void setTelemetryVisuals(double steeringAngleRad, bool braking, double speed) {
        steeringAngleRad_ = steeringAngleRad;
        braking_ = braking;
        speed_ = speed;
        update();
    }

    [[nodiscard]] QRectF boundingRect() const override {
        const double pad = 1.5;
        return QRectF(-length_ * 0.5 - pad, -width_ * 0.5 - pad, length_ + 2.0 * pad, width_ + 2.0 * pad);
    }

    void paint(QPainter* painter,
               const QStyleOptionGraphicsItem* /*option*/,
               QWidget* /*widget*/) override {
        painter->setRenderHint(QPainter::Antialiasing, true);

        const double halfL = length_ * 0.5;
        const double halfW = width_ * 0.5;
        const double axleOffset = std::min(wheelbase_ * 0.5, halfL - 0.55);
        const double wheelTrack = halfW - 0.08;
        const double wheelLen = 0.72;
        const double wheelWid = 0.28;

        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, 120));
        painter->drawRoundedRect(QRectF(-halfL - 0.08, -halfW + 0.14, length_ + 0.16, width_ + 0.08), 0.48, 0.48);

        const auto drawWheel = [&](double cx, double cy, double angleDeg) {
            painter->save();
            painter->translate(cx, cy);
            painter->rotate(angleDeg);
            painter->setPen(QPen(QColor("#020617"), 0.06));
            painter->setBrush(QColor("#1e293b"));
            painter->drawRoundedRect(QRectF(-wheelLen * 0.5, -wheelWid * 0.5, wheelLen, wheelWid), 0.08, 0.08);
            painter->restore();
        };

        const double frontWheelAngleDeg = -qRadiansToDegrees(steeringAngleRad_);
        drawWheel(-axleOffset, -wheelTrack, 0.0);
        drawWheel(-axleOffset,  wheelTrack, 0.0);
        drawWheel( axleOffset, -wheelTrack, frontWheelAngleDeg);
        drawWheel( axleOffset,  wheelTrack, frontWheelAngleDeg);

        QLinearGradient beamGrad(halfL, 0.0, halfL + 4.8, 0.0);
        beamGrad.setColorAt(0.0, QColor(253, 224, 71, 65));
        beamGrad.setColorAt(1.0, QColor(253, 224, 71, 0));
        painter->setBrush(beamGrad);
        painter->setPen(Qt::NoPen);
        for (double side : {-1.0, 1.0}) {
            const double yCenter = side * (halfW - 0.34);
            QPolygonF cone;
            cone << QPointF(halfL - 0.05, yCenter - 0.14)
                 << QPointF(halfL + 4.8, yCenter - 0.85)
                 << QPointF(halfL + 4.8, yCenter + 0.85)
                 << QPointF(halfL - 0.05, yCenter + 0.14);
            painter->drawPolygon(cone);
        }

        QLinearGradient bodyGrad(-halfL, -halfW, halfL, halfW);
        bodyGrad.setColorAt(0.0, QColor("#0284c7"));
        bodyGrad.setColorAt(0.55, QColor("#0ea5e9"));
        bodyGrad.setColorAt(1.0, QColor("#38bdf8"));
        painter->setBrush(bodyGrad);
        painter->setPen(QPen(QColor("#bae6fd"), 0.07));
        painter->drawRoundedRect(QRectF(-halfL, -halfW, length_, width_), 0.45, 0.45);

        painter->setPen(QPen(QColor("#0f172a"), 0.05));
        painter->setBrush(QColor("#0f172a"));
        QRectF cabinRect(-halfL * 0.52, -halfW * 0.72, length_ * 0.54, width_ * 0.72 * 2.0);
        painter->drawRoundedRect(cabinRect, 0.28, 0.28);

        painter->setBrush(QColor("#0369a1"));
        painter->setPen(Qt::NoPen);
        QRectF roofRect(-halfL * 0.32, -halfW * 0.56, length_ * 0.28, width_ * 0.56 * 2.0);
        painter->drawRoundedRect(roofRect, 0.16, 0.16);

        painter->setBrush(QColor("#e2e8f0"));
        painter->setPen(QPen(QColor("#0f172a"), 0.05));
        painter->drawEllipse(QPointF(-0.08, 0.0), 0.22, 0.22);
        painter->setBrush(QColor("#22d3ee"));
        painter->setPen(Qt::NoPen);
        painter->drawEllipse(QPointF(-0.08, 0.0), 0.09, 0.09);

        painter->setBrush(QColor("#fef08a"));
        painter->drawRoundedRect(QRectF(halfL - 0.18, -halfW + 0.20, 0.16, 0.34), 0.06, 0.06);
        painter->drawRoundedRect(QRectF(halfL - 0.18,  halfW - 0.54, 0.16, 0.34), 0.06, 0.06);

        const bool activeBrakeLight = braking_ || speed_ < -0.05;
        painter->setBrush(activeBrakeLight ? QColor("#ef4444") : QColor("#7f1d1d"));
        painter->drawRoundedRect(QRectF(-halfL + 0.03, -halfW + 0.20, 0.14, 0.34), 0.05, 0.05);
        painter->drawRoundedRect(QRectF(-halfL + 0.03,  halfW - 0.54, 0.14, 0.34), 0.05, 0.05);
    }

private:
    double length_;
    double width_;
    double wheelbase_;
    double steeringAngleRad_{0.0};
    bool braking_{false};
    double speed_{0.0};
};

SimulationView::SimulationView(QWidget* parent)
    : QGraphicsView(parent),
      scene_(new QGraphicsScene(this)) {
    setScene(scene_);
    setFocusPolicy(Qt::StrongFocus);
    setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setDragMode(QGraphicsView::NoDrag);

    scene_->setSceneRect(-400.0, -400.0, 800.0, 800.0);

    // Simulated sensor FOV polygon
    sensorFovPoly_ = scene_->addPolygon(
        QPolygonF(),
        QPen(QColor(56, 189, 248, 70), 0.12),
        QBrush(QColor(56, 189, 248, 28))
    );
    sensorFovPoly_->setZValue(6.0);
    sensorFovPoly_->setVisible(false);

    // Global A* planned route overlay (cyan)
    routeOutlineItem_ = scene_->addPath(
        QPainterPath(),
        QPen(QColor(34, 211, 238, 65), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    routeOutlineItem_->setZValue(8.0);
    routeOutlineItem_->setVisible(false);

    routeLineItem_ = scene_->addPath(
        QPainterPath(),
        QPen(QColor("#22d3ee"), 0.50, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
    );
    routeLineItem_->setZValue(9.0);
    routeLineItem_->setVisible(false);

    // Local DWA obstacle-avoidance trajectory (distinct lime-yellow)
    localTrajectoryItem_ = scene_->addPath(
        QPainterPath(),
        QPen(QColor("#a3e635"), 0.42, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin)
    );
    localTrajectoryItem_->setZValue(15.0);
    localTrajectoryItem_->setVisible(false);

    routeStartMarker_ = scene_->addEllipse(
        -1.4, -1.4, 2.8, 2.8,
        QPen(QColor("#38bdf8"), 0.25),
        QBrush(QColor(56, 189, 248, 60))
    );
    routeStartMarker_->setZValue(10.0);
    routeStartMarker_->setVisible(false);

    routeGoalMarker_ = scene_->addEllipse(
        -1.7, -1.7, 3.4, 3.4,
        QPen(QColor("#10b981"), 0.30),
        QBrush(QColor(16, 185, 129, 85))
    );
    routeGoalMarker_->setZValue(10.0);
    routeGoalMarker_->setVisible(false);

    lookAheadTether_ = scene_->addLine(QLineF(), QPen(QColor("#f472b6"), 0.16, Qt::DashLine));
    lookAheadTether_->setZValue(11.0);
    lookAheadTether_->setVisible(false);

    lookAheadMarker_ = scene_->addEllipse(
        -0.7, -0.7, 1.4, 1.4,
        QPen(QColor("#f472b6"), 0.22),
        QBrush(QColor(244, 114, 182, 95))
    );
    lookAheadMarker_->setZValue(12.0);
    lookAheadMarker_->setVisible(false);

    vehicleItem_ = new VehicleGraphicsItem(4.5, 1.9, 2.7);
    scene_->addItem(vehicleItem_);

    resetTransform();
    scale(zoomScale_, zoomScale_);
    centerOn(0.0, 0.0);
}

void SimulationView::setVehicleDimensions(double lengthMeters, double widthMeters, double wheelbaseMeters) {
    if (vehicleItem_) {
        vehicleItem_->setDimensions(lengthMeters, widthMeters, wheelbaseMeters);
    }
}

void SimulationView::setRoadGraph(const autosimx::world::RoadGraph& graph) {
    clearRoadItems();

    constexpr double shoulderWidth = 9.8;
    constexpr double asphaltWidth = 8.4;

    std::set<std::pair<autosimx::world::NodeId, autosimx::world::NodeId>> drawnUndirected;

    for (const auto& node : graph.nodes()) {
        for (const auto& edge : graph.edgesFrom(node.id)) {
            const auto a = std::min(edge.from, edge.to);
            const auto b = std::max(edge.from, edge.to);
            const bool bidirectional = graph.hasEdge(edge.to, edge.from);

            if (bidirectional && !drawnUndirected.emplace(a, b).second) {
                continue;
            }

            const QPointF p1 = worldToScene(graph.node(edge.from).position);
            const QPointF p2 = worldToScene(graph.node(edge.to).position);

            auto* shoulder = scene_->addLine(
                QLineF(p1, p2),
                QPen(QColor("#1e293b"), shoulderWidth, Qt::SolidLine, Qt::RoundCap)
            );
            shoulder->setZValue(0.0);
            roadItems_.push_back(shoulder);

            auto* asphalt = scene_->addLine(
                QLineF(p1, p2),
                QPen(QColor("#27303f"), asphaltWidth, Qt::SolidLine, Qt::RoundCap)
            );
            asphalt->setZValue(1.0);
            roadItems_.push_back(asphalt);

            QPen centerPen(bidirectional ? QColor("#f59e0b") : QColor("#fb923c"),
                           0.18, Qt::CustomDashLine, Qt::FlatCap);
            centerPen.setDashPattern({2.4, 2.4});
            auto* centerLine = scene_->addLine(QLineF(p1, p2), centerPen);
            centerLine->setZValue(2.0);
            roadItems_.push_back(centerLine);

            if (!bidirectional) {
                const QPointF mid = 0.5 * (p1 + p2);
                const QPointF dir = p2 - p1;
                const double len = std::hypot(dir.x(), dir.y());
                if (len > 1e-3) {
                    const QPointF u(dir.x() / len, dir.y() / len);
                    const QPointF n(-u.y(), u.x());
                    QPolygonF arrow;
                    arrow << (mid + u * 2.2)
                          << (mid - u * 1.4 + n * 1.2)
                          << (mid - u * 0.6)
                          << (mid - u * 1.4 - n * 1.2);
                    auto* arrowItem = scene_->addPolygon(arrow, QPen(Qt::NoPen), QBrush(QColor("#fb923c")));
                    arrowItem->setZValue(3.0);
                    roadItems_.push_back(arrowItem);
                }
            }
        }
    }

    for (const auto& node : graph.nodes()) {
        const QPointF pos = worldToScene(node.position);

        auto* pad = scene_->addEllipse(
            pos.x() - 4.6, pos.y() - 4.6, 9.2, 9.2,
            QPen(QColor("#334155"), 0.14), QBrush(QColor("#2c3647"))
        );
        pad->setZValue(1.5);
        roadItems_.push_back(pad);

        auto* nodeDot = scene_->addEllipse(
            pos.x() - 0.85, pos.y() - 0.85, 1.7, 1.7,
            QPen(QColor("#64748b"), 0.16), QBrush(QColor("#0f172a"))
        );
        nodeDot->setZValue(3.0);
        roadItems_.push_back(nodeDot);

        auto* label = scene_->addSimpleText(QString("N%1").arg(node.id));
        label->setBrush(QColor("#94a3b8"));
        label->setScale(1.1);
        label->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        label->setPos(pos.x() + 1.4, pos.y() - 1.4);
        label->setZValue(4.0);
        roadItems_.push_back(label);
    }

    setStaticObstacles(graph.staticObstacles());
    setTrafficLights(graph.trafficLights());
}

void SimulationView::setTrafficLights(const std::vector<autosimx::world::TrafficLight>& lights) {
    clearTrafficLightItems();

    for (const auto& light : lights) {
        const auto& cfg = light.config();
        const auto phase = light.phase();

        // Stop line perpendicular to approachHeading
        const double perpAngle = cfg.approachHeading + M_PI_2;
        const double halfBar = 2.6;
        const double dx = halfBar * std::cos(perpAngle);
        const double dy = halfBar * std::sin(perpAngle);
        const QPointF p1 = worldToScene(cfg.stopLinePosition.x - dx, cfg.stopLinePosition.y - dy);
        const QPointF p2 = worldToScene(cfg.stopLinePosition.x + dx, cfg.stopLinePosition.y + dy);

        QColor barColor("#e2e8f0");
        if (phase == autosimx::world::SignalPhase::Red) {
            barColor = QColor("#ef4444");
        } else if (phase == autosimx::world::SignalPhase::Yellow) {
            barColor = QColor("#f59e0b");
        }
        auto* stopBar = scene_->addLine(QLineF(p1, p2), QPen(barColor, 0.36, Qt::SolidLine, Qt::FlatCap));
        stopBar->setZValue(5.0);
        trafficLightItems_.push_back(stopBar);

        // Signal housing box
        const QPointF housingPos = worldToScene(cfg.position);
        auto* housing = scene_->addRect(
            -0.9, -2.1, 1.8, 4.2,
            QPen(QColor("#64748b"), 0.14),
            QBrush(QColor("#0f172a"))
        );
        housing->setPos(housingPos);
        housing->setZValue(22.0);
        trafficLightItems_.push_back(housing);

        const auto addLamp = [&](double offsetY, const QColor& onColor, const QColor& offColor, bool active) {
            auto* lamp = scene_->addEllipse(
                -0.5, offsetY - 0.5, 1.0, 1.0,
                QPen(active ? onColor.lighter(130) : QColor("#1e293b"), 0.10),
                QBrush(active ? onColor : offColor)
            );
            lamp->setParentItem(housing);
        };

        addLamp(-1.25, QColor("#ef4444"), QColor("#450a0a"), phase == autosimx::world::SignalPhase::Red);
        addLamp( 0.00, QColor("#facc15"), QColor("#422006"), phase == autosimx::world::SignalPhase::Yellow);
        addLamp( 1.25, QColor("#22c55e"), QColor("#052e16"), phase == autosimx::world::SignalPhase::Green);
    }
}

void SimulationView::setTrafficVehicles(const std::vector<autosimx::traffic::TrafficVehicle>& vehicles) {
    clearTrafficVehicleItems();

    for (const auto& tv : vehicles) {
        const auto& s = tv.state();
        const double len = tv.config().length;
        const double wid = tv.config().width;
        const double halfL = 0.5 * len;
        const double halfW = 0.5 * wid;

        auto* body = scene_->addRect(
            -halfL, -halfW, len, wid,
            QPen(QColor("#fed7aa"), 0.10),
            QBrush(QColor("#d97706"))
        );
        body->setPos(worldToScene(s.x, s.y));
        body->setRotation(-qRadiansToDegrees(s.heading));
        body->setZValue(21.0);
        trafficVehicleItems_.push_back(body);

        // Cabin windshield
        auto* cabin = scene_->addRect(
            -halfL * 0.48, -halfW * 0.68, len * 0.50, wid * 0.68 * 2.0,
            Qt::NoPen,
            QBrush(QColor("#1e293b"))
        );
        cabin->setParentItem(body);

        // Taillights brighten red when stopped or braking
        const bool braking = (tv.behaviorState() == autosimx::traffic::TrafficBehaviorState::StopAtRedLight ||
                              s.acceleration < -0.3 || s.speed < 0.2);
        const QBrush tailBrush(braking ? QColor("#ef4444") : QColor("#7f1d1d"));
        auto* tl1 = scene_->addRect(-halfL + 0.04, -halfW + 0.18, 0.14, 0.34, Qt::NoPen, tailBrush);
        auto* tl2 = scene_->addRect(-halfL + 0.04,  halfW - 0.52, 0.14, 0.34, Qt::NoPen, tailBrush);
        tl1->setParentItem(body);
        tl2->setParentItem(body);

        // Compact state tag
        QString tag = "TV";
        switch (tv.behaviorState()) {
        case autosimx::traffic::TrafficBehaviorState::FollowLane:           tag = "LANE"; break;
        case autosimx::traffic::TrafficBehaviorState::MaintainSafeDistance: tag = "GAP";  break;
        case autosimx::traffic::TrafficBehaviorState::StopAtRedLight:       tag = "RED";  break;
        case autosimx::traffic::TrafficBehaviorState::ProceedAtGreenLight:  tag = "GO";   break;
        case autosimx::traffic::TrafficBehaviorState::TurnAtIntersection:   tag = "TURN"; break;
        }
        auto* textItem = scene_->addSimpleText(QString("V%1:%2").arg(tv.id()).arg(tag));
        textItem->setBrush(QColor("#fde68a"));
        textItem->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
        textItem->setPos(worldToScene(s.x, s.y) + QPointF(1.4, -2.0));
        textItem->setZValue(23.0);
        trafficVehicleItems_.push_back(textItem);
    }
}

void SimulationView::setStaticObstacles(const std::vector<autosimx::world::StaticObstacle>& obstacles) {
    clearObstacleItems();

    for (const auto& obs : obstacles) {
        auto* rectItem = scene_->addRect(
            -0.5 * obs.length,
            -0.5 * obs.width,
            obs.length,
            obs.width,
            QPen(QColor("#fca5a5"), 0.18),
            QBrush(QColor("#dc2626"))
        );
        rectItem->setPos(worldToScene(obs.position));
        rectItem->setRotation(-qRadiansToDegrees(obs.heading));
        rectItem->setZValue(14.0);
        obstacleItems_.push_back(rectItem);

        // Diagonal hazard stripe accent inside obstacle
        auto* stripe = scene_->addLine(
            QLineF(-0.4 * obs.length, -0.35 * obs.width, 0.4 * obs.length, 0.35 * obs.width),
            QPen(QColor("#fef08a"), 0.16)
        );
        stripe->setParentItem(rectItem);

        auto* stripe2 = scene_->addLine(
            QLineF(-0.4 * obs.length, 0.35 * obs.width, 0.4 * obs.length, -0.35 * obs.width),
            QPen(QColor("#fef08a"), 0.16)
        );
        stripe2->setParentItem(rectItem);
    }
}

void SimulationView::setSensorScan(const autosimx::perception::SensorScan& scan) {
    clearSensorHitItems();

    if (scan.rays.empty() || !vehicleItem_) {
        sensorFovPoly_->setVisible(false);
        return;
    }

    QPolygonF fovPoly;
    fovPoly << vehicleItem_->pos();
    for (const auto& ray : scan.rays) {
        const QPointF hitScene = worldToScene(ray.hitPoint);
        fovPoly << hitScene;

        if (ray.hit) {
            auto* hitDot = scene_->addEllipse(
                hitScene.x() - 0.30, hitScene.y() - 0.30, 0.60, 0.60,
                QPen(Qt::NoPen),
                QBrush(QColor("#fb923c"))
            );
            hitDot->setZValue(16.0);
            sensorHitItems_.push_back(hitDot);
        }
    }

    sensorFovPoly_->setPolygon(fovPoly);
    sensorFovPoly_->setVisible(true);
}

void SimulationView::setPlannedRoute(const std::vector<autosimx::world::Vec2>& waypoints,
                                     const std::optional<autosimx::world::Vec2>& lookAhead) {
    if (waypoints.empty()) {
        routeOutlineItem_->setVisible(false);
        routeLineItem_->setVisible(false);
        routeStartMarker_->setVisible(false);
        routeGoalMarker_->setVisible(false);
        lookAheadMarker_->setVisible(false);
        lookAheadTether_->setVisible(false);
        return;
    }

    QPainterPath path;
    path.moveTo(worldToScene(waypoints.front()));
    for (std::size_t i = 1; i < waypoints.size(); ++i) {
        path.lineTo(worldToScene(waypoints[i]));
    }

    routeOutlineItem_->setPath(path);
    routeOutlineItem_->setVisible(true);
    routeLineItem_->setPath(path);
    routeLineItem_->setVisible(true);

    const QPointF startPt = worldToScene(waypoints.front());
    const QPointF goalPt = worldToScene(waypoints.back());
    routeStartMarker_->setPos(startPt);
    routeStartMarker_->setVisible(true);
    routeGoalMarker_->setPos(goalPt);
    routeGoalMarker_->setVisible(true);

    if (lookAhead.has_value() && vehicleItem_) {
        const QPointF laPt = worldToScene(*lookAhead);
        lookAheadMarker_->setPos(laPt);
        lookAheadMarker_->setVisible(true);
        lookAheadTether_->setLine(QLineF(vehicleItem_->pos(), laPt));
        lookAheadTether_->setVisible(true);
    } else {
        lookAheadMarker_->setVisible(false);
        lookAheadTether_->setVisible(false);
    }
}

void SimulationView::setLocalTrajectory(const std::vector<autosimx::world::Vec2>& trajectory) {
    if (trajectory.size() < 2) {
        localTrajectoryItem_->setVisible(false);
        return;
    }

    QPainterPath path;
    path.moveTo(worldToScene(trajectory.front()));
    for (std::size_t i = 1; i < trajectory.size(); ++i) {
        path.lineTo(worldToScene(trajectory[i]));
    }
    localTrajectoryItem_->setPath(path);
    localTrajectoryItem_->setVisible(true);
}

void SimulationView::updateVehicleState(const autosimx::vehicle::VehicleState& state, bool braking) {
    if (!vehicleItem_) {
        return;
    }

    vehicleItem_->setPos(worldToScene(state.x, state.y));
    vehicleItem_->setRotation(-qRadiansToDegrees(state.heading));
    vehicleItem_->setTelemetryVisuals(state.steeringAngle, braking, state.speed);

    if (followVehicle_) {
        centerOn(vehicleItem_);
    }
}

void SimulationView::setFollowVehicle(bool follow) {
    followVehicle_ = follow;
}

autosimx::vehicle::ControlCommand SimulationView::currentControlCommand(double maxSteeringAngle) const noexcept {
    autosimx::vehicle::ControlCommand cmd{};

    const bool forward = pressedKeys_.contains(Qt::Key_W) || pressedKeys_.contains(Qt::Key_Up);
    const bool reverse = pressedKeys_.contains(Qt::Key_S) || pressedKeys_.contains(Qt::Key_Down);
    const bool left    = pressedKeys_.contains(Qt::Key_A) || pressedKeys_.contains(Qt::Key_Left);
    const bool right   = pressedKeys_.contains(Qt::Key_D) || pressedKeys_.contains(Qt::Key_Right);
    const bool brake   = pressedKeys_.contains(Qt::Key_Space);

    if (forward && !reverse) {
        cmd.throttle = 1.0;
    } else if (reverse && !forward) {
        cmd.throttle = -0.65;
    }

    if (brake) {
        cmd.brake = 1.0;
    }

    if (left && !right) {
        cmd.targetSteeringAngle = maxSteeringAngle;
    } else if (right && !left) {
        cmd.targetSteeringAngle = -maxSteeringAngle;
    } else {
        cmd.targetSteeringAngle = 0.0;
    }

    return cmd;
}

void SimulationView::keyPressEvent(QKeyEvent* event) {
    if (event->isAutoRepeat()) {
        event->accept();
        return;
    }

    const int key = event->key();
    if (key == Qt::Key_P) {
        emit pauseToggled();
        event->accept();
        return;
    }
    if (key == Qt::Key_R) {
        clearPressedKeys();
        emit resetRequested();
        event->accept();
        return;
    }

    switch (key) {
    case Qt::Key_W:
    case Qt::Key_A:
    case Qt::Key_S:
    case Qt::Key_D:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Space:
        pressedKeys_.insert(key);
        event->accept();
        break;
    default:
        QGraphicsView::keyPressEvent(event);
        break;
    }
}

void SimulationView::keyReleaseEvent(QKeyEvent* event) {
    if (event->isAutoRepeat()) {
        event->accept();
        return;
    }

    const int key = event->key();
    if (pressedKeys_.remove(key)) {
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

void SimulationView::wheelEvent(QWheelEvent* event) {
    const double factor = event->angleDelta().y() > 0 ? 1.12 : (1.0 / 1.12);
    const double nextZoom = std::clamp(zoomScale_ * factor, 2.5, 40.0);
    const double applied = nextZoom / zoomScale_;
    zoomScale_ = nextZoom;
    scale(applied, applied);
    event->accept();
}

void SimulationView::drawBackground(QPainter* painter, const QRectF& rect) {
    painter->fillRect(rect, QColor("#0b1120"));

    constexpr double minorStep = 10.0;
    constexpr double majorStep = 50.0;

    const double left   = std::floor(rect.left() / minorStep) * minorStep;
    const double right  = std::ceil(rect.right() / minorStep) * minorStep;
    const double top    = std::floor(rect.top() / minorStep) * minorStep;
    const double bottom = std::ceil(rect.bottom() / minorStep) * minorStep;

    QPen minorPen(QColor("#141e30"), 0.08);
    QPen majorPen(QColor("#1e2d47"), 0.16);

    for (double x = left; x <= right; x += minorStep) {
        const bool isMajor = std::abs(std::fmod(x, majorStep)) < 1e-3;
        painter->setPen(isMajor ? majorPen : minorPen);
        painter->drawLine(QPointF(x, top), QPointF(x, bottom));
    }
    for (double y = top; y <= bottom; y += minorStep) {
        const bool isMajor = std::abs(std::fmod(y, majorStep)) < 1e-3;
        painter->setPen(isMajor ? majorPen : minorPen);
        painter->drawLine(QPointF(left, y), QPointF(right, y));
    }
}

void SimulationView::drawForeground(QPainter* painter, const QRectF& /*rect*/) {
    painter->save();
    painter->resetTransform();

    const QRectF pillRect(14.0, 14.0, 760.0, 32.0);
    painter->setPen(QPen(QColor("#334155"), 1.0));
    painter->setBrush(QColor(15, 23, 42, 215));
    painter->drawRoundedRect(pillRect, 8.0, 8.0);

    painter->setPen(QColor("#cbd5e1"));
    QFont font = painter->font();
    font.setPointSize(11);
    font.setWeight(QFont::Medium);
    painter->setFont(font);
    painter->drawText(
        pillRect.adjusted(12.0, 0.0, -12.0, 0.0),
        Qt::AlignVCenter | Qt::AlignLeft,
        "Manual: WASD/Arrows, Space Brake | P Pause | R Reset | Cyan: Global A* | Lime: Local DWA | Simulated FOV"
    );
    painter->restore();
}

void SimulationView::clearRoadItems() {
    for (QGraphicsItem* item : roadItems_) {
        scene_->removeItem(item);
        delete item;
    }
    roadItems_.clear();
}

void SimulationView::clearObstacleItems() {
    for (QGraphicsItem* item : obstacleItems_) {
        scene_->removeItem(item);
        delete item;
    }
    obstacleItems_.clear();
}

void SimulationView::clearTrafficLightItems() {
    for (QGraphicsItem* item : trafficLightItems_) {
        scene_->removeItem(item);
        delete item;
    }
    trafficLightItems_.clear();
}

void SimulationView::clearTrafficVehicleItems() {
    for (QGraphicsItem* item : trafficVehicleItems_) {
        scene_->removeItem(item);
        delete item;
    }
    trafficVehicleItems_.clear();
}

void SimulationView::clearSensorHitItems() {
    for (QGraphicsItem* item : sensorHitItems_) {
        scene_->removeItem(item);
        delete item;
    }
    sensorHitItems_.clear();
}

void SimulationView::clearPressedKeys() {
    pressedKeys_.clear();
}

} // namespace autosimx::ui
