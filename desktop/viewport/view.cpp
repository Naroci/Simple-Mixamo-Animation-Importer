#include "view.h"
#include "pose.h"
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
uniform int partId;
uniform bool partSelected;
out vec3 n; out vec2 texcoord; out float influence;
out vec4 vertexWeights; flat out ivec4 vertexJoints;
mat4 joint(int i){int k=5*i;return mat4(texelFetch(bones,k),texelFetch(bones,k+1),texelFetch(bones,k+2),texelFetch(bones,k+3));}
void main(){
    mat4 m=model;
    influence=0;vertexWeights=vec4(0);vertexJoints=ivec4(-1);
    if(skinned && dot(weights,vec4(1))>0.0){
        m=mat4(0);
        for(int i=0;i<4;++i)if(weights[i]>0.0){
            int j=int(joints[i]);
            m+=weights[i]*joint(j);
            vec2 meta=texelFetch(bones,5*j+4).xy;
            vertexJoints[i]=int(meta.x);
            vertexWeights[i]=weights[i]/dot(weights,vec4(1));
            influence+=vertexWeights[i]*meta.y;
        }
        m/=dot(weights,vec4(1));
    }
    if(!skinned && partId>=0){vertexJoints.x=partId;vertexWeights.x=1;influence=partSelected?1:0;}
    n=transpose(inverse(mat3(m)))*normal; texcoord=uv;
    gl_Position=vp*m*vec4(position,1);
})";
constexpr auto fragmentShader = R"(#version 330 core
in vec3 n; in vec2 texcoord; in float influence; out vec4 color;
uniform bool maskOnly;
uniform vec4 factor; uniform sampler2D diffuse; uniform bool textured;
void main(){
    vec4 base=factor;
    if(textured)base*=texture(diffuse,texcoord);
    if(base.a<0.1)discard;
    if(maskOnly){color=vec4(influence,0,0,1);return;}
    vec3 normal=normalize(n);
    float light=0.47+0.45*max(0.0,dot(normal,normalize(vec3(-0.6,1.0,0.85))))+0.16*max(0.0,normal.x);
    vec3 shaded=pow(max(base.rgb*light,vec3(0)),vec3(1.0/2.2));
    color=vec4(mix(shaded,vec3(1.0,0.75,0.03)*(0.78+0.22*clamp(light,0.0,1.0)),0.88*smoothstep(0.03,0.88,influence)),base.a);
})";
// Each covered fragment votes for the joint with the greatest interpolated skin weight.
// The depth buffer selects the visible triangle, including across different meshes/skins.
constexpr auto pickGeometry = R"(#version 330 core
layout(triangles) in; layout(triangle_strip,max_vertices=3) out;
in vec4 vertexWeights[]; flat in ivec4 vertexJoints[]; in vec2 texcoord[];
flat out ivec4 ids[3]; flat out vec4 weightsAtVertex[3]; out vec3 bary; out vec2 uv;
void main(){
    for(int v=0;v<3;++v){
        for(int j=0;j<3;++j){ids[j]=vertexJoints[j];weightsAtVertex[j]=vertexWeights[j];}
        bary=vec3(0); bary[v]=1; uv=texcoord[v];
        gl_Position=gl_in[v].gl_Position; EmitVertex();
    }
    EndPrimitive();
})";
constexpr auto pickFragment = R"(#version 330 core
flat in ivec4 ids[3]; flat in vec4 weightsAtVertex[3]; in vec3 bary; in vec2 uv; out vec4 color;
uniform vec4 factor; uniform bool textured; uniform sampler2D diffuse;
void main(){
    if(factor.a*(textured?texture(diffuse,uv).a:1.0)<0.1)discard;
    int winner=-1;float maximum=0;
    for(int v=0;v<3;++v)for(int k=0;k<4;++k){
        int id=ids[v][k];if(id<0)continue;
        float total=0;
        for(int j=0;j<3;++j)total+=bary[j]*dot(weightsAtVertex[j],vec4(equal(ids[j],ivec4(id))));
        if(total>maximum){maximum=total;winner=id;}
    }
    int code=winner+1;
    color=vec4(code&255,(code>>8)&255,(code>>16)&255,255)/255.0;
})";
constexpr auto outlineFragment = R"(#version 330 core
in vec2 ndc;out vec4 color;uniform sampler2D mask;uniform vec2 pixel;
void main(){
    vec2 uv=ndc*0.5+0.5;
    float a=texture(mask,uv).r, low=a, high=a;
    for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y){
        float n=texture(mask,uv+vec2(x,y)*pixel).r;low=min(low,n);high=max(high,n);
    }
    if(low>=0.45 || high<0.45)discard;
    color=vec4(0.13,0.90,0.99,1);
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
    setMouseTracking(true);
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
        if (editingMask && scene)
            paintSelection(painter);
        if (overlayDraw && scene)
            overlayDraw(*this, painter);
        if (!paneName.isEmpty()) {
            painter.setPen(Qt::white);
            painter.drawText(13, 22, paneName);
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
    maskBuffer.reset();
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
    ready = ready && pickProgram.addShaderFromSourceCode(QOpenGLShader::Vertex, vertexShader) &&
            pickProgram.addShaderFromSourceCode(QOpenGLShader::Geometry, pickGeometry) &&
            pickProgram.addShaderFromSourceCode(QOpenGLShader::Fragment, pickFragment) &&
            pickProgram.link() &&
            outlineProgram.addShaderFromSourceCode(QOpenGLShader::Vertex, floorVertex) &&
            outlineProgram.addShaderFromSourceCode(QOpenGLShader::Fragment, outlineFragment) &&
            outlineProgram.link();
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
    refreshMask();
}
void View::changeClip(int index) {
    if (!scene)
        return;
    changeClip(index >= 0 ? &scene->clips.at(index) : nullptr);
}
void View::changeClip(const Clip *clip) {
    scene->evaluate(clip, 0);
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
    refreshMask();
}
void View::frameJoint(int joint) {
    if (!scene || joint < 0) {
        frame();
        return;
    }
    target = origin(scene->nodes.at(joint).world);
    if (scene->hips >= 0) {
        auto d = origin(scene->nodes[scene->hips].world) - clipOrigin;
        target -= QVector3D(d.x(), 0, d.z());
    }
    int parent = scene->nodes[joint].parent;
    distance =
        parent < 0
            ? extent
            : std::max(extent * .1f,
                       (origin(scene->nodes[parent].world) - origin(scene->nodes[joint].world)).length() *
                           4.f);
    refreshMask();
}
void View::frameArms() {
    yaw = -70;
    pitch = 9;
    frame();
    distance = extent * 1.15f;
    refreshMask();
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
    refreshMask();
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
    auto vp = cameraMatrix();
    drawGrid(vp);
    if (scene) {
        renderMeshes(program, vp);
        if (editingMask && meshMask && !selectedBones.isEmpty()) {
            prepareMaskBuffer();
            if (maskBuffer->isValid()) {
                maskBuffer->bind();
                glClearColor(0, 0, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                renderMeshes(program, vp, true);
                glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
                glDisable(GL_DEPTH_TEST);
                outlineProgram.bind();
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, maskBuffer->texture());
                outlineProgram.setUniformValue("mask", 0);
                outlineProgram.setUniformValue("pixel", QVector2D(1.f / width(), 1.f / height()));
                glBindVertexArray(lineVao);
                glDrawArrays(GL_TRIANGLES, 0, 3);
                glBindVertexArray(0);
                outlineProgram.release();
            }
        }
        if ((bones && !editingMask) || (poseBones && editingMask && !meshMask && !inFront)) {
            std::vector<QVector3D> segments;
            for (auto &skin : scene->skins)
                for (int j : skin.joints) {
                    int parent = scene->nodes[j].parent;
                    if (std::find(skin.joints.begin(), skin.joints.end(), parent) == skin.joints.end())
                        continue;
                    segments.push_back(scene->nodes[parent].world.column(3).toVector3D());
                    segments.push_back(scene->nodes[j].world.column(3).toVector3D());
                }
            if (inFront)
                glDisable(GL_DEPTH_TEST);
            drawLines(segments, vp, {0.25f, 0.82f, 1, 1});
        }
    }
    glDisable(GL_DEPTH_TEST);
}
void View::prepareMaskBuffer() {
    QSize size(qRound(width() * devicePixelRatioF()), qRound(height() * devicePixelRatioF()));
    if (!maskBuffer || maskBuffer->size() != size)
        maskBuffer = std::make_unique<QOpenGLFramebufferObject>(size, QOpenGLFramebufferObject::Depth);
}
void View::renderMeshes(QOpenGLShaderProgram &shader, const QMatrix4x4 &vp, bool maskOnly) {
    shader.bind();
    if (&shader == &program)
        shader.setUniformValue("maskOnly", maskOnly);
    shader.setUniformValue("vp", vp);
    shader.setUniformValue("bones", 1);
    shader.setUniformValue("diffuse", 0);
    for (size_t i = 0; i < meshes.size(); ++i) {
        auto &p = scene->parts[i];
        shader.setUniformValue("model", scene->nodes[p.node].world);
        bool skinned = p.skin >= 0 && p.skin < int(scene->skins.size());
        shader.setUniformValue("skinned", skinned);
        shader.setUniformValue("partId", poseBones ? p.node : -1);
        shader.setUniformValue("partSelected", editingMask && meshMask && selectedBones.contains(p.node));
        if (skinned) {
            auto &skin = scene->skins[p.skin];
            std::vector<float> palette;
            palette.reserve(skin.joints.size() * 20);
            for (size_t j = 0; j < skin.joints.size(); ++j) {
                auto m = scene->nodes[skin.joints[j]].world * skin.inverseBind[j];
                palette.insert(palette.end(), m.constData(), m.constData() + 16);
                palette.insert(palette.end(),
                               {float(skin.joints[j]),
                                editingMask && meshMask && selectedBones.contains(skin.joints[j]) ? 1.f : 0.f,
                                0, 0});
            }
            glActiveTexture(GL_TEXTURE1);
            glBindBuffer(GL_TEXTURE_BUFFER, jointsBuffer);
            glBufferData(GL_TEXTURE_BUFFER, palette.size() * sizeof(float), palette.data(), GL_STREAM_DRAW);
            glBindTexture(GL_TEXTURE_BUFFER, jointsTexture);
            glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, jointsBuffer);
        }
        glActiveTexture(GL_TEXTURE0);
        bool texture = p.image >= 0 && p.image < int(textures.size());
        shader.setUniformValue("textured", texture);
        shader.setUniformValue("factor", p.color);
        if (texture)
            glBindTexture(GL_TEXTURE_2D, textures[p.image]);
        glBindVertexArray(meshes[i].vao);
        glDrawElements(GL_TRIANGLES, p.indices.size(), GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
    shader.release();
}
float View::pixelScale(QVector3D pivot) const {
    float depth = orthographic ? distance : (cameraMatrix() * QVector4D(pivot, 1)).w();
    return 2 * depth * std::tan(qDegreesToRadians(21.f)) / std::max(1, height());
}
QMatrix4x4 View::cameraMatrix() const {
    QMatrix4x4 proj, cam;
    if (orthographic) {
        float half = distance * std::tan(qDegreesToRadians(21.f)),
              halfWidth = half * width() / std::max(1, height());
        proj.ortho(-halfWidth, halfWidth, -half, half, -extent * 60, distance + extent * 60);
    } else
        proj.perspective(42, float(width()) / std::max(1, height()),
                         std::max(extent * 0.00001f, distance * 0.001f), distance + extent * 60);
    auto direction = back(yaw, pitch);
    auto center = target;
    if (scene && scene->hips >= 0) {
        auto motion = scene->nodes[scene->hips].world.column(3).toVector3D() - clipOrigin;
        center += QVector3D(motion.x(), 0, motion.z());
    }
    cam.lookAt(center + distance * direction, center, {0, 1, 0});
    return proj * cam;
}
void View::setPreview(const Clip &clip, double time) {
    scene->evaluate(&clip, time);
    refreshMask();
}
void View::refreshMask() {
    if (synchronize)
        synchronize();
    overlay->update();
    update();
}
void View::mousePressEvent(QMouseEvent *e) {
    previous = e->position();
    setFocus();
    if (scene && editingMask && picked && e->button() == Qt::LeftButton &&
        !(e->modifiers() & Qt::AltModifier)) {
        draggingMask = true;
        stroke = {previous};
        if (auto notify = drawing)
            notify(true);
        overlay->update();
    }
}
void View::mouseMoveEvent(QMouseEvent *e) {
    if (draggingMask) {
        if (selectionTool == SelectionTool::Lasso || stroke.size() == 1)
            stroke << e->position();
        else
            stroke.last() = e->position();
        overlay->update();
        return;
    }
    auto delta = e->position() - previous;
    previous = e->position();
    if (!(e->buttons() & (Qt::MiddleButton | Qt::LeftButton)))
        return;
    if (orthographic || panTool || e->modifiers().testFlag(Qt::ShiftModifier)) {
        auto right = QVector3D::crossProduct({0, 1, 0}, back(yaw, pitch)).normalized();
        auto up = QVector3D::crossProduct(back(yaw, pitch), right);
        target += (-right * delta.x() + up * delta.y()) * (0.77f * distance / std::max(height(), 1));
    } else {
        yaw -= delta.x() * 0.4;
        pitch = std::clamp(pitch + float(delta.y()) * 0.4f, -89.f, 89.f);
        overlay->update();
    }
    if (sideNavigation)
        sideNavigation();
    refreshMask();
}
void View::wheelEvent(QWheelEvent *e) {
    if (draggingMask)
        return;
    distance = std::clamp(distance * float(std::pow(1.2, -e->angleDelta().y() / 120.)), extent * 0.01f,
                          extent * 1000);
    if (sideNavigation)
        sideNavigation();
    refreshMask();
}
