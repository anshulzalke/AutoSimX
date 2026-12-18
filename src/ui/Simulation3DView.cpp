#include "Simulation3DView.h"

#include <QFont>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QSurfaceFormat>
#include <QWheelEvent>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>

namespace autosimx::ui {

namespace {

constexpr const char* kVertexShaderSrc = R"(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

uniform mat4 uMvp;
uniform mat4 uModel;

out vec3 vNormalWorld;

void main() {
    vNormalWorld = mat3(uModel) * aNormal;
    gl_Position = uMvp * vec4(aPos, 1.0);
}
)";

constexpr const char* kFragmentShaderSrc = R"(
#version 330 core
in vec3 vNormalWorld;

uniform vec4 uColor;
uniform vec3 uLightDir;
uniform int uUseLighting;

out vec4 fragColor;

void main() {
    if (uUseLighting == 0) {
        fragColor = uColor;
        return;
    }
    vec3 n = normalize(vNormalWorld);
    float diff = max(dot(n, normalize(uLightDir)), 0.0);
    float ambient = 0.42;
    float hemi = 0.12 * clamp(n.z * 0.5 + 0.5, 0.0, 1.0);
    vec3 litColor = uColor.rgb * (ambient + hemi + 0.58 * diff);
    fragColor = vec4(litColor, uColor.a);
}
)";

// 7-segment style bitmask encoding (bits: top, top-left, top-right, mid, bot-left, bot-right, bot)
void appendLetterSegments(char ch,
                          float lx, float ly,
                          float letterW, float letterH, float stroke,
                          std::vector<std::array<float, 4>>& outBoxes) {
    const float hw = 0.5f * letterW;
    const float hh = 0.5f * letterH;
    const auto addH = [&](float yOff) {
        outBoxes.push_back({lx, ly + yOff, letterW, stroke});
    };
    const auto addV = [&](float xOff, float yOff, float h) {
        outBoxes.push_back({lx + xOff, ly + yOff, stroke, h});
    };

    switch (ch) {
    case 'S':
        addH(hh - 0.5f * stroke);
        addH(0.0f);
        addH(-hh + 0.5f * stroke);
        addV(-hw + 0.5f * stroke,  0.25f * letterH, 0.5f * letterH);
        addV( hw - 0.5f * stroke, -0.25f * letterH, 0.5f * letterH);
        break;
    case 'T':
        addH(hh - 0.5f * stroke);
        addV(0.0f, 0.0f, letterH);
        break;
    case 'O':
        addH(hh - 0.5f * stroke);
        addH(-hh + 0.5f * stroke);
        addV(-hw + 0.5f * stroke, 0.0f, letterH);
        addV( hw - 0.5f * stroke, 0.0f, letterH);
        break;
    case 'P':
        addH(hh - 0.5f * stroke);
        addH(0.0f);
        addV(-hw + 0.5f * stroke, 0.0f, letterH);
        addV( hw - 0.5f * stroke, 0.25f * letterH, 0.5f * letterH);
        break;
    default:
        break;
    }
}

} // namespace

class Simulation3DView::LabelOverlayWidget : public QWidget {
public:
    explicit LabelOverlayWidget(QWidget* parent = nullptr)
        : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_TranslucentBackground, true);
    }

    void setLabels(std::vector<Simulation3DView::ScreenLabel> labels) {
        labels_ = std::move(labels);
        update();
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        if (labels_.empty()) {
            return;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        QFont font = p.font();
        font.setPointSize(10);
        font.setWeight(QFont::Bold);
        p.setFont(font);

        for (const auto& lbl : labels_) {
            const QRectF pill(lbl.x - 42.0f, lbl.y - 11.0f, 84.0f, 20.0f);
            p.setPen(QPen(lbl.color, 1.2));
            p.setBrush(QColor(11, 17, 32, 215));
            p.drawRoundedRect(pill, 6.0, 6.0);
            p.setPen(lbl.color);
            p.drawText(pill, Qt::AlignCenter, lbl.text);
        }
    }

private:
    std::vector<Simulation3DView::ScreenLabel> labels_;
};

Simulation3DView::Simulation3DView(QWidget* parent)
    : QOpenGLWidget(parent),
      labelOverlay_(new LabelOverlayWidget(this)) {
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSamples(4);
    setFormat(fmt);
    setFocusPolicy(Qt::StrongFocus);
    labelOverlay_->resize(size());
}

Simulation3DView::~Simulation3DView() {
    if (!glReady_) {
        return;
    }
    makeCurrent();
    cubeVao_.destroy();
    cubeVbo_.destroy();
    dynamicVao_.destroy();
    dynamicVbo_.destroy();
    shader_.reset();
    doneCurrent();
}

void Simulation3DView::updateSnapshot(
    const std::vector<autosimx::core::MonitoredEgoInfo>& egos,
    const std::vector<autosimx::traffic::TrafficVehicle>& traffic,
    const std::vector<autosimx::core::MonitoringLink>& links,
    const std::vector<autosimx::world::StaticObstacle>& obstacles,
    const std::vector<autosimx::world::TrafficLight>& lights) {
    egos_ = egos;
    traffic_ = traffic;
    links_ = links;
    obstacles_ = obstacles;
    lights_ = lights;
    update();
}

void Simulation3DView::setHighlightedVehicle(const QString& label) {
    highlightedLabel_ = label;
    update();
}

void Simulation3DView::resetCamera() {
    cameraYawDeg_ = -38.0f;
    cameraPitchDeg_ = 54.0f;
    cameraDistance_ = 58.0f;
    cameraTarget_ = QVector3D(0.0f, 0.0f, 0.0f);
    update();
}

void Simulation3DView::initializeGL() {
    initializeOpenGLFunctions();

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_MULTISAMPLE);
    glClearColor(0.11f, 0.15f, 0.18f, 1.0f);

    shader_ = std::make_unique<QOpenGLShaderProgram>();
    shader_->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShaderSrc);
    shader_->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShaderSrc);
    shader_->link();

    initUnitMeshes();
    glReady_ = true;
}

void Simulation3DView::resizeGL(int w, int h) {
    const int dpr = static_cast<int>(devicePixelRatioF());
    glViewport(0, 0, w * dpr, h * dpr);
}

void Simulation3DView::resizeEvent(QResizeEvent* event) {
    QOpenGLWidget::resizeEvent(event);
    if (labelOverlay_) {
        labelOverlay_->setGeometry(rect());
    }
}

void Simulation3DView::initUnitMeshes() {
    // Unit cube centered at origin with side length 1.0 ([-0.5, +0.5]^3)
    constexpr float h = 0.5f;
    const std::vector<VertexPCN> cubeVerts{
        // +Z (top)
        {-h, -h,  h, 0, 0, 1}, { h, -h,  h, 0, 0, 1}, { h,  h,  h, 0, 0, 1},
        {-h, -h,  h, 0, 0, 1}, { h,  h,  h, 0, 0, 1}, {-h,  h,  h, 0, 0, 1},
        // -Z (bottom)
        {-h,  h, -h, 0, 0, -1}, { h,  h, -h, 0, 0, -1}, { h, -h, -h, 0, 0, -1},
        {-h,  h, -h, 0, 0, -1}, { h, -h, -h, 0, 0, -1}, {-h, -h, -h, 0, 0, -1},
        // +X (front)
        { h, -h, -h, 1, 0, 0}, { h,  h, -h, 1, 0, 0}, { h,  h,  h, 1, 0, 0},
        { h, -h, -h, 1, 0, 0}, { h,  h,  h, 1, 0, 0}, { h, -h,  h, 1, 0, 0},
        // -X (back)
        {-h,  h, -h, -1, 0, 0}, {-h, -h, -h, -1, 0, 0}, {-h, -h,  h, -1, 0, 0},
        {-h,  h, -h, -1, 0, 0}, {-h, -h,  h, -1, 0, 0}, {-h,  h,  h, -1, 0, 0},
        // +Y (left)
        {-h,  h, -h, 0, 1, 0}, {-h,  h,  h, 0, 1, 0}, { h,  h,  h, 0, 1, 0},
        {-h,  h, -h, 0, 1, 0}, { h,  h,  h, 0, 1, 0}, { h,  h, -h, 0, 1, 0},
        // -Y (right)
        {-h, -h,  h, 0, -1, 0}, {-h, -h, -h, 0, -1, 0}, { h, -h, -h, 0, -1, 0},
        {-h, -h,  h, 0, -1, 0}, { h, -h, -h, 0, -1, 0}, { h, -h,  h, 0, -1, 0},
    };

    cubeVao_.create();
    cubeVao_.bind();
    cubeVbo_.create();
    cubeVbo_.bind();
    cubeVbo_.allocate(cubeVerts.data(), static_cast<int>(cubeVerts.size() * sizeof(VertexPCN)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(VertexPCN), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(VertexPCN),
                          reinterpret_cast<void*>(3 * sizeof(float)));
    cubeVao_.release();

    dynamicVao_.create();
    dynamicVao_.bind();
    dynamicVbo_.create();
    dynamicVbo_.bind();
    dynamicVbo_.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(VertexPCN), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(VertexPCN),
                          reinterpret_cast<void*>(3 * sizeof(float)));
    dynamicVao_.release();
}

void Simulation3DView::paintGL() {
    if (!glReady_ || !shader_) {
        return;
    }

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const float aspect = height() > 0 ? static_cast<float>(width()) / static_cast<float>(height()) : 1.0f;
    QMatrix4x4 proj;
    proj.perspective(42.0f, aspect, 1.0f, 500.0f);

    const float yawRad = qDegreesToRadians(cameraYawDeg_);
    const float pitchRad = qDegreesToRadians(cameraPitchDeg_);
    const float horiz = cameraDistance_ * std::cos(pitchRad);
    const QVector3D eye(
        cameraTarget_.x() + horiz * std::cos(yawRad),
        cameraTarget_.y() + horiz * std::sin(yawRad),
        cameraTarget_.z() + cameraDistance_ * std::sin(pitchRad)
    );

    QMatrix4x4 view;
    view.lookAt(eye, cameraTarget_, QVector3D(0.0f, 0.0f, 1.0f));
    const QMatrix4x4 vp = proj * view;

    shader_->bind();
    shader_->setUniformValue("uLightDir", QVector3D(0.42f, -0.48f, 0.76f));

    // 1. Road environment, crosswalks, STOP markings, sidewalks, buildings, hedges, bus stop
    drawEnvironment(vp);

    // 2. Static obstacles (if any)
    for (const auto& obs : obstacles_) {
        drawShadowQuad(vp, static_cast<float>(obs.position.x + 0.35),
                       static_cast<float>(obs.position.y - 0.35),
                       static_cast<float>(obs.length), static_cast<float>(obs.width),
                       static_cast<float>(obs.heading), 0.38f);
        QMatrix4x4 model;
        model.translate(static_cast<float>(obs.position.x), static_cast<float>(obs.position.y), 0.55f);
        model.rotate(static_cast<float>(qRadiansToDegrees(obs.heading)), 0.0f, 0.0f, 1.0f);
        model.scale(static_cast<float>(obs.length), static_cast<float>(obs.width), 1.1f);
        drawBox(vp * model, model, QVector4D(0.88f, 0.24f, 0.20f, 1.0f), true);
    }

    // 3. Curved trajectory ribbons (Red for Ego-Red, Blue for Ego-Blue)
    for (const auto& ego : egos_) {
        const QVector4D ribbonColor = (ego.egoIndex == 0)
            ? QVector4D(0.95f, 0.24f, 0.24f, 0.78f)
            : QVector4D(0.24f, 0.55f, 0.98f, 0.78f);
        drawTrajectoryRibbon(vp, ego.trajectory, ribbonColor);
    }

    // 4. 5 Green Traffic Vehicles
    for (const auto& tv : traffic_) {
        const QString lbl = QString::fromStdString(
            tv.config().label.empty() ? ("Traffic-" + std::to_string(tv.id())) : tv.config().label
        );
        const bool selected = (!highlightedLabel_.isEmpty() && highlightedLabel_ == lbl);
        drawVehicle(vp, tv.state(), tv.config().length, tv.config().width,
                    QVector4D(0.16f, 0.78f, 0.35f, 1.0f), selected);
    }

    // 5. Primary & Secondary Ego Vehicles (Ego-Red, Ego-Blue)
    for (const auto& ego : egos_) {
        const QVector4D color = (ego.egoIndex == 0)
            ? QVector4D(0.92f, 0.16f, 0.18f, 1.0f)
            : QVector4D(0.18f, 0.48f, 0.96f, 1.0f);
        const bool selected = (!highlightedLabel_.isEmpty() &&
                               highlightedLabel_ == QString::fromStdString(ego.label));
        drawVehicle(vp, ego.state, 4.5, 1.9, color, selected);
    }

    // 6. Active Monitoring / Perception Links + endpoint dots
    drawMonitoringLinks(vp);

    shader_->release();

    // Update projected 2D decision badges over each ego car
    if (labelOverlay_) {
        std::vector<ScreenLabel> screenLabels;
        screenLabels.reserve(egos_.size());
        for (const auto& ego : egos_) {
            const QVector4D clip = vp * QVector4D(
                static_cast<float>(ego.state.x),
                static_cast<float>(ego.state.y),
                2.5f,
                1.0f
            );
            if (clip.w() > 0.1f) {
                const float ndcX = clip.x() / clip.w();
                const float ndcY = clip.y() / clip.w();
                if (ndcX >= -1.0f && ndcX <= 1.0f && ndcY >= -1.0f && ndcY <= 1.0f) {
                    const float sx = 0.5f * (ndcX + 1.0f) * static_cast<float>(width());
                    const float sy = 0.5f * (1.0f - ndcY) * static_cast<float>(height());
                    QColor badgeColor("#4ade80");
                    switch (ego.v2vSignal) {
                    case autosimx::coordination::V2VSignal::Proceed:      badgeColor = QColor("#4ade80"); break;
                    case autosimx::coordination::V2VSignal::Turning:      badgeColor = QColor("#86efac"); break;
                    case autosimx::coordination::V2VSignal::Yielding:     badgeColor = QColor("#facc15"); break;
                    case autosimx::coordination::V2VSignal::Stopping:     badgeColor = QColor("#f87171"); break;
                    case autosimx::coordination::V2VSignal::ChangingPath: badgeColor = QColor("#22d3ee"); break;
                    }
                    const QString tag = QString::fromStdString(
                        autosimx::coordination::V2VCoordinator::signalToString(ego.v2vSignal)
                    );
                    screenLabels.push_back(ScreenLabel{sx, sy, tag, badgeColor});
                }
            }
        }
        labelOverlay_->setLabels(std::move(screenLabels));
    }
}

void Simulation3DView::drawBox(const QMatrix4x4& mvp,
                               const QMatrix4x4& model,
                               const QVector4D& color,
                               bool lit) {
    cubeVao_.bind();
    shader_->setUniformValue("uMvp", mvp);
    shader_->setUniformValue("uModel", model);
    shader_->setUniformValue("uColor", color);
    shader_->setUniformValue("uUseLighting", lit ? 1 : 0);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    cubeVao_.release();
}

void Simulation3DView::drawShadowQuad(const QMatrix4x4& vp,
                                      float cx, float cy,
                                      float length, float width,
                                      float headingRad,
                                      float alpha) {
    QMatrix4x4 model;
    model.translate(cx, cy, 0.015f);
    model.rotate(static_cast<float>(qRadiansToDegrees(headingRad)), 0.0f, 0.0f, 1.0f);
    model.scale(length * 1.06f, width * 1.12f, 0.01f);
    drawBox(vp * model, model, QVector4D(0.03f, 0.04f, 0.06f, alpha), false);
}

void Simulation3DView::drawVehicle(const QMatrix4x4& vp,
                                   const autosimx::vehicle::VehicleState& state,
                                   double length, double width,
                                   const QVector4D& bodyColor,
                                   bool highlighted) {
    const float x = static_cast<float>(state.x);
    const float y = static_cast<float>(state.y);
    const float hdgDeg = static_cast<float>(qRadiansToDegrees(state.heading));
    const float len = static_cast<float>(length);
    const float wid = static_cast<float>(width);

    // Highlight halo on road when clicked in Multi-Vehicle Monitor
    if (highlighted) {
        QMatrix4x4 halo;
        halo.translate(x, y, 0.03f);
        halo.rotate(hdgDeg, 0.0f, 0.0f, 1.0f);
        halo.scale(len + 1.3f, wid + 1.3f, 0.03f);
        drawBox(vp * halo, halo, QVector4D(0.98f, 0.80f, 0.15f, 0.75f), false);
    }

    // Soft cast ground shadow
    drawShadowQuad(vp, x + 0.45f, y - 0.45f, len, wid, static_cast<float>(state.heading), 0.38f);

    QMatrix4x4 base;
    base.translate(x, y, 0.0f);
    base.rotate(hdgDeg, 0.0f, 0.0f, 1.0f);

    // 4 wheels
    const float axX = 0.32f * len;
    const float axY = 0.46f * wid;
    for (float wx : {-axX, axX}) {
        for (float wy : {-axY, axY}) {
            QMatrix4x4 wModel = base;
            wModel.translate(wx, wy, 0.24f);
            wModel.scale(0.68f, 0.24f, 0.48f);
            drawBox(vp * wModel, wModel, QVector4D(0.08f, 0.09f, 0.11f, 1.0f), true);
        }
    }

    // Lower body chassis
    {
        QMatrix4x4 m = base;
        m.translate(0.0f, 0.0f, 0.50f);
        m.scale(len, wid, 0.58f);
        drawBox(vp * m, m, bodyColor, true);
    }

    // Upper cabin
    {
        QMatrix4x4 m = base;
        m.translate(-0.18f, 0.0f, 1.02f);
        m.scale(len * 0.54f, wid * 0.84f, 0.52f);
        drawBox(vp * m, m, bodyColor * 0.92f, true);
    }

    // Front & rear dark tinted windshield glass
    {
        QMatrix4x4 m = base;
        m.translate(len * 0.09f, 0.0f, 1.00f);
        m.scale(0.22f, wid * 0.78f, 0.42f);
        drawBox(vp * m, m, QVector4D(0.09f, 0.13f, 0.20f, 1.0f), true);
    }

    // Headlights
    for (float side : {-0.34f * wid, 0.34f * wid}) {
        QMatrix4x4 m = base;
        m.translate(len * 0.50f, side, 0.52f);
        m.scale(0.08f, 0.28f, 0.16f);
        drawBox(vp * m, m, QVector4D(0.99f, 0.94f, 0.65f, 1.0f), false);
    }

    // Taillights
    for (float side : {-0.34f * wid, 0.34f * wid}) {
        QMatrix4x4 m = base;
        m.translate(-len * 0.50f, side, 0.52f);
        m.scale(0.08f, 0.28f, 0.16f);
        const bool braking = state.speed < 0.2 || state.acceleration < -0.2;
        drawBox(vp * m, m, braking ? QVector4D(1.0f, 0.15f, 0.15f, 1.0f) : QVector4D(0.50f, 0.08f, 0.08f, 1.0f), false);
    }
}

void Simulation3DView::drawEnvironment(const QMatrix4x4& vp) {
    // Ground turf / urban base
    {
        QMatrix4x4 m;
        m.translate(0.0f, 0.0f, -0.06f);
        m.scale(260.0f, 260.0f, 0.05f);
        drawBox(vp * m, m, QVector4D(0.16f, 0.22f, 0.19f, 1.0f), true);
    }

    // 4 raised concrete corner sidewalks & curbs fitted inside the perimeter road grid (x=+/-60, y=+/-50)
    constexpr float swCenterX = 30.0f;
    constexpr float swCenterY = 25.0f;
    constexpr float swSizeX = 50.8f;
    constexpr float swSizeY = 40.8f;
    for (float sx : {-swCenterX, swCenterX}) {
        for (float sy : {-swCenterY, swCenterY}) {
            QMatrix4x4 curb;
            curb.translate(sx, sy, 0.08f);
            curb.scale(swSizeX, swSizeY, 0.18f);
            drawBox(vp * curb, curb, QVector4D(0.32f, 0.36f, 0.42f, 1.0f), true);

            QMatrix4x4 inner;
            inner.translate(sx, sy, 0.11f);
            inner.scale(swSizeX - 1.0f, swSizeY - 1.0f, 0.16f);
            drawBox(vp * inner, inner, QVector4D(0.24f, 0.30f, 0.27f, 1.0f), true);
        }
    }

    // 4-way central asphalt roads + perimeter avenue roads (9.2 m wide, lanes +/-2.25 m)
    {
        for (float ry : {0.0f, -50.0f, 50.0f}) {
            QMatrix4x4 hRoad;
            hRoad.translate(0.0f, ry, -0.01f);
            hRoad.scale(240.0f, 9.2f, 0.04f);
            drawBox(vp * hRoad, hRoad, QVector4D(0.18f, 0.21f, 0.26f, 1.0f), true);
        }

        for (float rx : {0.0f, -60.0f, 60.0f}) {
            QMatrix4x4 vRoad;
            vRoad.translate(rx, 0.0f, -0.008f);
            vRoad.scale(9.2f, 240.0f, 0.04f);
            drawBox(vp * vRoad, vRoad, QVector4D(0.18f, 0.21f, 0.26f, 1.0f), true);
        }
    }

    // Double yellow centerlines across central and perimeter roads
    const QVector4D yellowColor(0.96f, 0.68f, 0.12f, 1.0f);
    const QVector4D whiteColor(0.88f, 0.91f, 0.95f, 1.0f);
    for (float sign : {-1.0f, 1.0f}) {
        for (float off : {-0.14f, 0.14f}) {
            QMatrix4x4 mh;
            mh.translate(sign * 30.0f, off, 0.02f);
            mh.scale(44.0f, 0.10f, 0.015f);
            drawBox(vp * mh, mh, yellowColor, false);

            QMatrix4x4 mv;
            mv.translate(off, sign * 25.0f, 0.02f);
            mv.scale(0.10f, 34.0f, 0.015f);
            drawBox(vp * mv, mv, yellowColor, false);
        }
    }
    for (float off : {-0.14f, 0.14f}) {
        for (float ry : {-50.0f, 50.0f}) {
            for (float segX : {-30.0f, 30.0f}) {
                QMatrix4x4 pmh;
                pmh.translate(segX, ry + off, 0.02f);
                pmh.scale(46.0f, 0.10f, 0.015f);
                drawBox(vp * pmh, pmh, yellowColor, false);
            }
        }
        for (float rx : {-60.0f, 60.0f}) {
            for (float segY : {-25.0f, 25.0f}) {
                QMatrix4x4 pmv;
                pmv.translate(rx + off, segY, 0.02f);
                pmv.scale(0.10f, 36.0f, 0.015f);
                drawBox(vp * pmv, pmv, yellowColor, false);
            }
        }
    }

    // Crosswalks & stop bars on all 4 approaches (aligned with right-hand approach lanes)
    for (float sign : {-1.0f, 1.0f}) {
        // Stop lines: West=(-6.5, -2.25), East=(+6.5, +2.25), North=(-2.25, +6.5), South=(+2.25, -6.5)
        QMatrix4x4 sh;
        sh.translate(sign * 6.5f, sign * 2.25f, 0.022f);
        sh.scale(0.32f, 4.2f, 0.015f);
        drawBox(vp * sh, sh, whiteColor, false);

        QMatrix4x4 sv;
        sv.translate(-sign * 2.25f, sign * 6.5f, 0.022f);
        sv.scale(4.2f, 0.32f, 0.015f);
        drawBox(vp * sv, sv, whiteColor, false);

        // Crosswalk zebra stripes
        for (int k = -3; k <= 3; ++k) {
            const float lanePos = static_cast<float>(k) * 1.15f;
            QMatrix4x4 cwh;
            cwh.translate(sign * 5.2f, lanePos, 0.02f);
            cwh.scale(1.8f, 0.48f, 0.015f);
            drawBox(vp * cwh, cwh, whiteColor, false);

            QMatrix4x4 cwv;
            cwv.translate(lanePos, sign * 5.2f, 0.02f);
            cwv.scale(0.48f, 1.8f, 0.015f);
            drawBox(vp * cwv, cwv, whiteColor, false);
        }
    }

    // "STOP" pavement markings before each approach stop line
    drawStopWord(vp, -9.2f, -2.25f, 0.0f);
    drawStopWord(vp,  9.2f,  2.25f, static_cast<float>(M_PI));
    drawStopWord(vp,  2.25f, -9.2f, static_cast<float>(M_PI_2));
    drawStopWord(vp, -2.25f,  9.2f, static_cast<float>(-M_PI_2));

    // Low-poly 3D corner buildings with cast shadows
    struct BuildingSpec {
        float x, y, w, d, h;
        QVector4D color;
    };
    const std::vector<BuildingSpec> buildings{
        {-16.5f,  17.0f, 11.0f, 11.0f, 12.0f, QVector4D(0.42f, 0.47f, 0.54f, 1.0f)},
        {-30.0f,  16.0f, 10.0f,  9.0f,  8.5f, QVector4D(0.50f, 0.44f, 0.41f, 1.0f)},
        { 18.0f,  18.0f, 13.0f, 11.0f, 15.0f, QVector4D(0.36f, 0.43f, 0.52f, 1.0f)},
        { 17.5f, -17.5f, 11.0f, 12.0f, 10.5f, QVector4D(0.48f, 0.48f, 0.45f, 1.0f)},
        {-18.0f, -18.5f, 12.0f, 10.0f, 13.5f, QVector4D(0.39f, 0.44f, 0.49f, 1.0f)},
    };
    for (const auto& b : buildings) {
        drawShadowQuad(vp, b.x + 1.8f, b.y - 1.8f, b.w, b.d, 0.0f, 0.28f);

        QMatrix4x4 body;
        body.translate(b.x, b.y, 0.18f + 0.5f * b.h);
        body.scale(b.w, b.d, b.h);
        drawBox(vp * body, body, b.color, true);

        // Roof parapet cap
        QMatrix4x4 roof;
        roof.translate(b.x, b.y, 0.18f + b.h + 0.22f);
        roof.scale(b.w + 0.4f, b.d + 0.4f, 0.44f);
        drawBox(vp * roof, roof, b.color * 0.72f, true);
    }

    // Hedge / bush row along North-West sidewalk edge
    for (int i = 0; i < 6; ++i) {
        const float hx = -8.0f - static_cast<float>(i) * 2.2f;
        const float hy = 7.4f;
        drawShadowQuad(vp, hx + 0.3f, hy - 0.3f, 1.7f, 1.1f, 0.0f, 0.28f);
        QMatrix4x4 hedge;
        hedge.translate(hx, hy, 0.65f);
        hedge.scale(1.75f, 1.1f, 0.95f);
        drawBox(vp * hedge, hedge, QVector4D(0.14f, 0.46f, 0.22f, 1.0f), true);
    }

    // Bus-stop shelter on South-East corner sidewalk
    {
        const float bx = 11.5f;
        const float by = -6.8f;
        drawShadowQuad(vp, bx + 0.5f, by - 0.5f, 4.4f, 1.8f, 0.0f, 0.30f);

        // Support posts
        for (float px : {bx - 1.9f, bx + 1.9f}) {
            QMatrix4x4 post;
            post.translate(px, by - 0.65f, 1.35f);
            post.scale(0.14f, 0.14f, 2.4f);
            drawBox(vp * post, post, QVector4D(0.70f, 0.74f, 0.80f, 1.0f), true);
        }
        // Back wall
        QMatrix4x4 back;
        back.translate(bx, by - 0.70f, 1.30f);
        back.scale(4.1f, 0.12f, 2.2f);
        drawBox(vp * back, back, QVector4D(0.25f, 0.36f, 0.46f, 0.75f), true);
        // Canopy roof
        QMatrix4x4 roof;
        roof.translate(bx, by, 2.58f);
        roof.scale(4.5f, 2.0f, 0.16f);
        drawBox(vp * roof, roof, QVector4D(0.22f, 0.28f, 0.36f, 1.0f), true);
        // Bench
        QMatrix4x4 bench;
        bench.translate(bx, by - 0.35f, 0.60f);
        bench.scale(2.8f, 0.52f, 0.14f);
        drawBox(vp * bench, bench, QVector4D(0.65f, 0.44f, 0.24f, 1.0f), true);
    }

    // 3D Traffic Light Masts
    for (const auto& light : lights_) {
        const auto& cfg = light.config();
        const float lx = static_cast<float>(cfg.position.x);
        const float ly = static_cast<float>(cfg.position.y);

        QMatrix4x4 pole;
        pole.translate(lx, ly, 2.0f);
        pole.scale(0.22f, 0.22f, 4.0f);
        drawBox(vp * pole, pole, QVector4D(0.35f, 0.40f, 0.46f, 1.0f), true);

        QMatrix4x4 head;
        head.translate(lx, ly, 4.1f);
        head.scale(0.65f, 0.65f, 1.55f);
        drawBox(vp * head, head, QVector4D(0.10f, 0.12f, 0.16f, 1.0f), true);

        QVector4D lampColor(0.2f, 0.9f, 0.35f, 1.0f);
        float zOff = 3.65f;
        if (light.phase() == autosimx::world::SignalPhase::Red) {
            lampColor = QVector4D(1.0f, 0.20f, 0.20f, 1.0f);
            zOff = 4.55f;
        } else if (light.phase() == autosimx::world::SignalPhase::Yellow) {
            lampColor = QVector4D(1.0f, 0.80f, 0.15f, 1.0f);
            zOff = 4.10f;
        }
        QMatrix4x4 bulb;
        bulb.translate(lx, ly, zOff);
        bulb.scale(0.72f, 0.72f, 0.38f);
        drawBox(vp * bulb, bulb, lampColor, false);
    }
}

void Simulation3DView::drawStopWord(const QMatrix4x4& vp, float cx, float cy, float headingRad) {
    // Draw block letters "STOP" upright facing incoming driver along headingRad
    const float letterW = 0.72f;
    const float letterH = 1.35f;
    const float stroke = 0.16f;
    const float spacing = 0.92f;
    const char word[] = {'S', 'T', 'O', 'P'};

    QMatrix4x4 base;
    base.translate(cx, cy, 0.024f);
    base.rotate(static_cast<float>(qRadiansToDegrees(headingRad)) - 90.0f, 0.0f, 0.0f, 1.0f);

    std::vector<std::array<float, 4>> boxes;
    for (int i = 0; i < 4; ++i) {
        const float lx = (static_cast<float>(i) - 1.5f) * spacing;
        appendLetterSegments(word[i], lx, 0.0f, letterW, letterH, stroke, boxes);
    }

    const QVector4D paintColor(0.92f, 0.94f, 0.96f, 0.92f);
    for (const auto& b : boxes) {
        QMatrix4x4 m = base;
        m.translate(b[0], b[1], 0.0f);
        m.scale(b[2], b[3], 0.01f);
        drawBox(vp * m, m, paintColor, false);
    }
}

void Simulation3DView::drawTrajectoryRibbon(const QMatrix4x4& vp,
                                            const std::vector<autosimx::world::Vec2>& points,
                                            const QVector4D& color) {
    if (points.size() < 2) {
        return;
    }

    constexpr float halfWidth = 0.38f;
    constexpr float zHeight = 0.06f;

    std::vector<VertexPCN> verts;
    verts.reserve((points.size() - 1) * 6);

    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const float x0 = static_cast<float>(points[i].x);
        const float y0 = static_cast<float>(points[i].y);
        const float x1 = static_cast<float>(points[i + 1].x);
        const float y1 = static_cast<float>(points[i + 1].y);

        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float len = std::hypot(dx, dy);
        if (len < 1e-4f) {
            continue;
        }
        const float nx = (-dy / len) * halfWidth;
        const float ny = ( dx / len) * halfWidth;

        const VertexPCN p0L{x0 + nx, y0 + ny, zHeight, 0, 0, 1};
        const VertexPCN p0R{x0 - nx, y0 - ny, zHeight, 0, 0, 1};
        const VertexPCN p1L{x1 + nx, y1 + ny, zHeight, 0, 0, 1};
        const VertexPCN p1R{x1 - nx, y1 - ny, zHeight, 0, 0, 1};

        verts.push_back(p0L);
        verts.push_back(p0R);
        verts.push_back(p1R);

        verts.push_back(p0L);
        verts.push_back(p1R);
        verts.push_back(p1L);
    }

    if (verts.empty()) {
        return;
    }

    dynamicVao_.bind();
    dynamicVbo_.bind();
    dynamicVbo_.allocate(verts.data(), static_cast<int>(verts.size() * sizeof(VertexPCN)));
    shader_->setUniformValue("uMvp", vp);
    shader_->setUniformValue("uModel", QMatrix4x4());
    shader_->setUniformValue("uColor", color);
    shader_->setUniformValue("uUseLighting", 0);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<int>(verts.size()));
    dynamicVao_.release();
}

void Simulation3DView::drawMonitoringLinks(const QMatrix4x4& vp) {
    if (links_.empty()) {
        return;
    }

    std::vector<VertexPCN> proceedLines;
    std::vector<VertexPCN> yieldLines;
    std::vector<VertexPCN> stopLines;
    std::vector<VertexPCN> rerouteLines;

    constexpr float linkZ = 1.35f;

    const auto signalForEgo = [&](std::size_t egoIdx) -> autosimx::coordination::V2VSignal {
        for (const auto& ego : egos_) {
            if (ego.egoIndex == egoIdx) {
                return ego.v2vSignal;
            }
        }
        return autosimx::coordination::V2VSignal::Proceed;
    };

    for (const auto& link : links_) {
        const float ex = static_cast<float>(link.egoPosition.x);
        const float ey = static_cast<float>(link.egoPosition.y);
        const float tx = static_cast<float>(link.targetPosition.x);
        const float ty = static_cast<float>(link.targetPosition.y);

        const auto sig = signalForEgo(link.egoIndex);
        QVector4D dotColor(0.22f, 0.88f, 0.45f, 1.0f);
        auto* targetVec = &proceedLines;

        switch (sig) {
        case autosimx::coordination::V2VSignal::Proceed:
        case autosimx::coordination::V2VSignal::Turning:
            targetVec = &proceedLines;
            dotColor = QVector4D(0.22f, 0.88f, 0.45f, 1.0f);
            break;
        case autosimx::coordination::V2VSignal::Yielding:
            targetVec = &yieldLines;
            dotColor = QVector4D(0.98f, 0.80f, 0.12f, 1.0f);
            break;
        case autosimx::coordination::V2VSignal::Stopping:
            targetVec = &stopLines;
            dotColor = QVector4D(0.98f, 0.25f, 0.25f, 1.0f);
            break;
        case autosimx::coordination::V2VSignal::ChangingPath:
            targetVec = &rerouteLines;
            dotColor = QVector4D(0.15f, 0.85f, 0.95f, 1.0f);
            break;
        }

        targetVec->push_back(VertexPCN{ex, ey, linkZ, 0, 0, 1});
        targetVec->push_back(VertexPCN{tx, ty, linkZ, 0, 0, 1});

        const float dx = tx - ex;
        const float dy = ty - ey;
        const float dist = std::hypot(dx, dy);

        if (dist > 0.5f) {
            const float ux = dx / dist;
            const float uy = dy / dist;
            QMatrix4x4 egoDot;
            egoDot.translate(ex + ux * std::min(2.4f, dist * 0.35f),
                             ey + uy * std::min(2.4f, dist * 0.35f),
                             linkZ);
            egoDot.scale(0.45f, 0.45f, 0.45f);
            drawBox(vp * egoDot, egoDot, dotColor, false);
        }

        QMatrix4x4 tgtDot;
        tgtDot.translate(tx, ty, linkZ);
        tgtDot.scale(0.40f, 0.40f, 0.40f);
        drawBox(vp * tgtDot, tgtDot, dotColor, false);
    }

    drawLineList(vp, proceedLines, QVector4D(0.22f, 0.88f, 0.45f, 0.95f), 2.5f);
    drawLineList(vp, yieldLines,   QVector4D(0.98f, 0.80f, 0.12f, 0.95f), 2.8f);
    drawLineList(vp, stopLines,    QVector4D(0.98f, 0.25f, 0.25f, 0.95f), 2.8f);
    drawLineList(vp, rerouteLines, QVector4D(0.15f, 0.85f, 0.95f, 0.95f), 2.8f);
}

void Simulation3DView::drawLineList(const QMatrix4x4& vp,
                                    const std::vector<VertexPCN>& verts,
                                    const QVector4D& color,
                                    float lineWidth) {
    if (verts.empty()) {
        return;
    }

    glLineWidth(lineWidth);
    dynamicVao_.bind();
    dynamicVbo_.bind();
    dynamicVbo_.allocate(verts.data(), static_cast<int>(verts.size() * sizeof(VertexPCN)));
    shader_->setUniformValue("uMvp", vp);
    shader_->setUniformValue("uModel", QMatrix4x4());
    shader_->setUniformValue("uColor", color);
    shader_->setUniformValue("uUseLighting", 0);
    glDrawArrays(GL_LINES, 0, static_cast<int>(verts.size()));
    dynamicVao_.release();
    glLineWidth(1.0f);
}

void Simulation3DView::mousePressEvent(QMouseEvent* event) {
    lastMousePos_ = event->pos();
    event->accept();
}

void Simulation3DView::mouseMoveEvent(QMouseEvent* event) {
    const QPoint delta = event->pos() - lastMousePos_;
    lastMousePos_ = event->pos();

    if (event->buttons() & Qt::LeftButton) {
        if (event->modifiers() & Qt::ShiftModifier) {
            const float yawRad = qDegreesToRadians(cameraYawDeg_);
            const float panScale = cameraDistance_ * 0.002f;
            const QVector3D right(-std::sin(yawRad), std::cos(yawRad), 0.0f);
            const QVector3D forward(-std::cos(yawRad), -std::sin(yawRad), 0.0f);
            cameraTarget_ += right * (static_cast<float>(delta.x()) * panScale);
            cameraTarget_ -= forward * (static_cast<float>(delta.y()) * panScale);
        } else {
            cameraYawDeg_ -= static_cast<float>(delta.x()) * 0.35f;
            cameraPitchDeg_ = std::clamp(cameraPitchDeg_ + static_cast<float>(delta.y()) * 0.30f, 18.0f, 86.0f);
        }
        update();
    } else if (event->buttons() & Qt::RightButton) {
        const float yawRad = qDegreesToRadians(cameraYawDeg_);
        const float panScale = cameraDistance_ * 0.002f;
        const QVector3D right(-std::sin(yawRad), std::cos(yawRad), 0.0f);
        const QVector3D forward(-std::cos(yawRad), -std::sin(yawRad), 0.0f);
        cameraTarget_ += right * (static_cast<float>(delta.x()) * panScale);
        cameraTarget_ -= forward * (static_cast<float>(delta.y()) * panScale);
        update();
    }
    event->accept();
}

void Simulation3DView::wheelEvent(QWheelEvent* event) {
    const float factor = event->angleDelta().y() > 0 ? 0.90f : 1.11f;
    cameraDistance_ = std::clamp(cameraDistance_ * factor, 16.0f, 150.0f);
    update();
    event->accept();
}

} // namespace autosimx::ui
