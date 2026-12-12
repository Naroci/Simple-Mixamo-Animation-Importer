#include "view.h"
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <functional>
#include <cstddef>

namespace {
class Hud : public QWidget {
  public:
    std::function<void(QPainter &)> draw;
    explicit Hud(QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setStyleSheet("background:transparent;");
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        draw(p);
    }
};
constexpr auto vertexShader = R"(#version 330 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec4 joints;
layout(location=4) in vec4 weights;
uniform mat4 vp, model;
uniform samplerBuffer bones;
uniform bool skinned;
out vec3 n; out vec2 texcoord;
mat4 joint(int i){int k=4*i;return mat4(texelFetch(bones,k),texelFetch(bones,k+1),texelFetch(bones,k+2),texelFetch(bones,k+3));}
void main(){
    mat4 m=model;
    if(skinned && dot(weights,vec4(1))>0.0){
        m=mat4(0);
        for(int i=0;i<4;++i)if(weights[i]>0.0)m+=weights[i]*joint(int(joints[i]));
        m/=dot(weights,vec4(1));
    }
    n=transpose(inverse(mat3(m)))*normal; texcoord=uv;
    gl_Position=vp*m*vec4(position,1);
})";
constexpr auto fragmentShader = R"(#version 330 core
in vec3 n; in vec2 texcoord; out vec4 color;
uniform vec4 factor; uniform sampler2D diffuse; uniform bool textured;
void main(){
    vec4 base=factor;
    if(textured)base*=texture(diffuse,texcoord);
    if(base.a<0.1)discard;
    vec3 normal=normalize(n);
    float light=0.47+0.45*max(0.0,dot(normal,normalize(vec3(-0.6,1.0,0.85))))+0.16*max(0.0,normal.x);
    color=vec4(pow(max(base.rgb*light,vec3(0)),vec3(1.0/2.2)),base.a);
})";
constexpr auto floorVertex = R"(#version 330 core
out vec2 ndc;
void main(){
    ndc = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0, 1);
})";
constexpr auto floorFragment = R"(#version 330 core
in vec2 ndc; out vec4 color;
uniform mat4 inverseVP;
uniform float ground, extent;
uniform vec3 anchor;
uniform bool hasModel;
void main(){
    vec4 nearH = inverseVP * vec4(ndc, -1, 1), farH = inverseVP * vec4(ndc, 1, 1);
    vec3 eye = nearH.xyz / nearH.w, ray = normalize(farH.xyz / farH.w - eye);
    vec3 backdrop = mix(vec3(0.137,0.15,0.17),vec3(0.082,0.09,0.107),ndc.y*0.5+0.5);
    color = vec4(backdrop,1);
    if(abs(ray.y) < 0.0001)return;
    float distance = (ground-eye.y)/ray.y;
    if(distance <= 0.0)return;
    vec2 point = (eye + distance*ray).xz;
    vec2 tile = point / (0.22 * extent);
    vec2 width = max(fwidth(tile),vec2(0.00001));
    vec2 line = abs(fract(tile+0.5)-0.5)/width;
    float coverage = 1.0-smoothstep(0.0,1.0,min(line.x,line.y));
    float fade = exp(-0.18*distance/extent);
    vec3 base = mix(backdrop,vec3(0.23,0.25,0.27),fade);
    base += coverage*fade*0.14;
    vec2 delta=(point-anchor.xz)/extent;
    if(hasModel)base *= 1.0-0.42*exp(-dot(delta,delta)*27.0);
    color=vec4(base,1);
})";
QVector3D back(float yaw, float pitch) {
    float y = qDegreesToRadians(yaw), p = qDegreesToRadians(pitch);
    return {std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p)};
}
} // namespace
View::View(QWidget *parent) : QOpenGLWidget(parent) {
    setMinimumSize(360, 270);
    setFocusPolicy(Qt::StrongFocus);
    setToolTip("Drag to orbit · Shift-drag to pan · Scroll to zoom · Double-click to frame");
    auto *hud = new Hud(this);
    overlay = hud;
    hud->draw = [this](QPainter &painter) {
        QMatrix4x4 cam;
        cam.lookAt(back(yaw, pitch), {0, 0, 0}, {0, 1, 0});
        QPointF origin(width() - 58, 53);
        const std::array<QColor, 3> colors = {QColor("#ed646a"), QColor("#6fd377"), QColor("#4ba8ff")};
        for (int i = 0; i < 3; ++i) {
            QVector3D axis;
            axis[i] = 1;
            auto v = cam.mapVector(axis);
            QPointF tip = origin + QPointF(v.x() * 30, -v.y() * 30);
            painter.setPen(QPen(colors[i], 2));
            painter.drawLine(origin, tip);
            painter.drawText(tip + QPointF(2, -2), QString("XYZ").mid(i, 1));
        }
        if (!scene) {
            painter.setPen(QColor("#d3dbe6"));
            painter.drawText(rect(), Qt::AlignCenter, "Open a model or drop an FBX or GLB here");
        }
    };
}
View::~View() {
    if (!ready)
        return;
    makeCurrent();
    clear();
    glDeleteTextures(1, &jointsTexture);
    glDeleteBuffers(1, &jointsBuffer);
    glDeleteVertexArrays(1, &lineVao);
    glDeleteBuffers(1, &lineVbo);
    doneCurrent();
}
void View::initializeGL() {
    if (!initializeOpenGLFunctions())
        return;
    ready = program.addShaderFromSourceCode(QOpenGLShader::Vertex, vertexShader) &&
            program.addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentShader) && program.link() &&
            lines.addShaderFromSourceCode(QOpenGLShader::Vertex,
                                          "#version 330 core\nlayout(location=0) in vec3 p; uniform mat4 vp; "
                                          "void main(){gl_Position=vp*vec4(p,1);}") &&
            lines.addShaderFromSourceCode(
                QOpenGLShader::Fragment,
                "#version 330 core\nuniform vec4 tint; out vec4 color; void main(){color=tint;}") &&
            lines.link() && floorProgram.addShaderFromSourceCode(QOpenGLShader::Vertex, floorVertex) &&
            floorProgram.addShaderFromSourceCode(QOpenGLShader::Fragment, floorFragment) &&
            floorProgram.link();
    if (!ready)
        return;
    glGenBuffers(1, &jointsBuffer);
    glGenTextures(1, &jointsTexture);
    glGenVertexArrays(1, &lineVao);
    glGenBuffers(1, &lineVbo);
    glBindVertexArray(lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QVector3D), nullptr);
    glEnableVertexAttribArray(0);
    glBindVertexArray(0);
}
void View::clear() {
    for (auto &m : meshes) {
        glDeleteVertexArrays(1, &m.vao);
        glDeleteBuffers(1, &m.vbo);
        glDeleteBuffers(1, &m.ibo);
    }
    if (!textures.empty())
        glDeleteTextures(textures.size(), textures.data());
    meshes.clear();
    textures.clear();
}
void View::setScene(std::shared_ptr<Scene> loaded, bool fit) {
    scene = std::move(loaded);
    dirty = true;
    if (fit && scene) {
        auto forward = scene->facing;
        if (std::hypot(forward.x(), forward.z()) > 1e-8)
            yaw = qRadiansToDegrees(std::atan2(forward.x(), forward.z())) + 34.f;
        frame();
    }
    overlay->update();
    update();
}
void View::changeClip(int index) {
    if (!scene)
        return;
    scene->evaluate(index, 0);
    scene->measure();
    const auto center = (scene->minimum + scene->maximum) * 0.5f;
    target += center - cameraAnchor;
    cameraAnchor = center;
    ground = scene->minimum.y();
    if (scene->hips >= 0)
        clipOrigin = scene->nodes[scene->hips].world.column(3).toVector3D();
}
void View::setPose(int index, double seconds) {
    if (scene)
        scene->evaluate(index, seconds);
    update();
}
void View::frame() {
    if (scene) {
        scene->measure();
        target = (scene->minimum + scene->maximum) * 0.5f;
        cameraAnchor = target;
        if (scene->hips >= 0)
            clipOrigin = scene->nodes[scene->hips].world.column(3).toVector3D();
        auto size = scene->maximum - scene->minimum;
        ground = scene->minimum.y();
        extent = std::max({size.x(), size.y(), size.z(), 0.00001f});
        float aspect = float(std::max(width(), 1)) / std::max(height(), 1);
        distance = 1.5f * std::max(size.y(), std::max(size.x(), size.z()) / aspect) + 0.5f * size.z();
        distance = std::max(distance, extent * 0.6f);
    }
    update();
}
void View::upload() {
    clear();
    dirty = false;
    if (!scene)
        return;
    textures.resize(scene->images.size());
    if (!textures.empty())
        glGenTextures(textures.size(), textures.data());
    for (size_t i = 0; i < textures.size(); ++i) {
        auto &img = scene->images[i];
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, img.width(), img.height(), 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, img.constBits());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    for (auto &p : scene->parts) {
        auto &m = meshes.emplace_back();
        glGenVertexArrays(1, &m.vao);
        glBindVertexArray(m.vao);
        glGenBuffers(1, &m.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, p.vertices.size() * sizeof(Vertex), p.vertices.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &m.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, p.indices.size() * sizeof(quint32), p.indices.data(),
                     GL_STATIC_DRAW);
        auto attr = [&](int k, int width, quintptr offset) {
            glEnableVertexAttribArray(k);
            glVertexAttribPointer(k, width, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                  reinterpret_cast<const void *>(offset));
        };
        attr(0, 3, offsetof(Vertex, position));
        attr(1, 3, offsetof(Vertex, normal));
        attr(2, 2, offsetof(Vertex, uv));
        attr(3, 4, offsetof(Vertex, joints));
        attr(4, 4, offsetof(Vertex, weights));
    }
    glBindVertexArray(0);
}
void View::drawLines(const std::vector<QVector3D> &points, const QMatrix4x4 &vp, QVector4D color) {
    lines.bind();
    lines.setUniformValue("vp", vp);
    lines.setUniformValue("tint", color);
    glBindVertexArray(lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo);
    glBufferData(GL_ARRAY_BUFFER, points.size() * sizeof(QVector3D), points.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_LINES, 0, points.size());
    glBindVertexArray(0);
    lines.release();
}
void View::drawGrid(const QMatrix4x4 &vp) {
    glDisable(GL_DEPTH_TEST);
    floorProgram.bind();
    floorProgram.setUniformValue("inverseVP", vp.inverted());
    floorProgram.setUniformValue("ground", ground);
    floorProgram.setUniformValue("extent", extent);
    floorProgram.setUniformValue("hasModel", bool(scene));
    auto anchor =
        scene && scene->hips >= 0 ? scene->nodes[scene->hips].world.column(3).toVector3D() : cameraAnchor;
    floorProgram.setUniformValue("anchor", anchor);
    glBindVertexArray(lineVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    floorProgram.release();
    glEnable(GL_DEPTH_TEST);
}
void View::resizeEvent(QResizeEvent *e) {
    QOpenGLWidget::resizeEvent(e);
    overlay->setGeometry(rect());
}
void View::paintGL() {
    if (!ready) {
        QPainter p(this);
        p.drawText(rect(), Qt::AlignCenter, "OpenGL 3.3 is required for the preview.");
        return;
    }
    if (dirty)
        upload();
    glViewport(0, 0, qRound(width() * devicePixelRatioF()), qRound(height() * devicePixelRatioF()));
    glClearColor(0.106f, 0.116f, 0.135f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    QMatrix4x4 proj, cam;
    proj.perspective(42, float(width()) / std::max(1, height()),
                     std::max(extent * 0.00001f, distance * 0.001f), distance + extent * 60);
    auto direction = back(yaw, pitch);
    auto center = target;
    if (scene && scene->hips >= 0) {
        auto motion = scene->nodes[scene->hips].world.column(3).toVector3D() - clipOrigin;
        center += QVector3D(motion.x(), 0, motion.z());
    }
    cam.lookAt(center + distance * direction, center, {0, 1, 0});
    auto vp = proj * cam;
    drawGrid(vp);
    if (scene) {
        program.bind();
        program.setUniformValue("vp", vp);
        program.setUniformValue("bones", 1);
        program.setUniformValue("diffuse", 0);
        for (size_t i = 0; i < meshes.size(); ++i) {
            auto &p = scene->parts[i];
            program.setUniformValue("model", scene->nodes[p.node].world);
            bool skinned = p.skin >= 0 && p.skin < int(scene->skins.size());
            program.setUniformValue("skinned", skinned);
            if (skinned) {
                auto &skin = scene->skins[p.skin];
                std::vector<float> palette;
                palette.reserve(skin.joints.size() * 16);
                for (size_t j = 0; j < skin.joints.size(); ++j) {
                    auto m = scene->nodes[skin.joints[j]].world * skin.inverseBind[j];
                    palette.insert(palette.end(), m.constData(), m.constData() + 16);
                }
                glActiveTexture(GL_TEXTURE1);
                glBindBuffer(GL_TEXTURE_BUFFER, jointsBuffer);
                glBufferData(GL_TEXTURE_BUFFER, palette.size() * sizeof(float), palette.data(),
                             GL_STREAM_DRAW);
                glBindTexture(GL_TEXTURE_BUFFER, jointsTexture);
                glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, jointsBuffer);
            }
            glActiveTexture(GL_TEXTURE0);
            bool texture = p.image >= 0 && p.image < int(textures.size());
            program.setUniformValue("textured", texture);
            program.setUniformValue("factor", p.color);
            if (texture)
                glBindTexture(GL_TEXTURE_2D, textures[p.image]);
            glBindVertexArray(meshes[i].vao);
            glDrawElements(GL_TRIANGLES, p.indices.size(), GL_UNSIGNED_INT, nullptr);
        }
        glBindVertexArray(0);
        program.release();
        if (bones) {
            std::vector<QVector3D> segments;
            for (auto &skin : scene->skins)
                for (int j : skin.joints) {
                    int parent = scene->nodes[j].parent;
                    if (std::find(skin.joints.begin(), skin.joints.end(), parent) == skin.joints.end())
                        continue;
                    segments.push_back(scene->nodes[parent].world.column(3).toVector3D());
                    segments.push_back(scene->nodes[j].world.column(3).toVector3D());
                }
            glDisable(GL_DEPTH_TEST);
            drawLines(segments, vp, {0.25f, 0.82f, 1, 1});
        }
    }
    glDisable(GL_DEPTH_TEST);
}
void View::mousePressEvent(QMouseEvent *e) {
    previous = e->position();
    setFocus();
}
void View::mouseMoveEvent(QMouseEvent *e) {
    auto delta = e->position() - previous;
    previous = e->position();
    if (!(e->buttons() & (Qt::MiddleButton | Qt::LeftButton)))
        return;
    if (panTool || e->modifiers().testFlag(Qt::ShiftModifier)) {
        auto right = QVector3D::crossProduct({0, 1, 0}, back(yaw, pitch)).normalized();
        auto up = QVector3D::crossProduct(back(yaw, pitch), right);
        target += (-right * delta.x() + up * delta.y()) * (0.77f * distance / std::max(height(), 1));
    } else {
        yaw -= delta.x() * 0.4;
        pitch = std::clamp(pitch + float(delta.y()) * 0.4f, -89.f, 89.f);
        overlay->update();
    }
    update();
}
void View::wheelEvent(QWheelEvent *e) {
    distance = std::clamp(distance * float(std::pow(1.2, -e->angleDelta().y() / 120.)), extent * 0.01f,
                          extent * 1000);
    update();
}
