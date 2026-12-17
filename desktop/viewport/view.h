#pragma once
#include "scene.h"
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <memory>
#include <QOpenGLFramebufferObject>
#include <QPolygonF>
#include <functional>

class View : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  public:
    explicit View(QWidget *parent = nullptr);
    ~View() override;
    void setScene(std::shared_ptr<Scene> loaded, bool fit);
    void setPose(int index, double seconds);
    void frame();
    void frameArms();
    void frameJoint(int joint);
    QMatrix4x4 cameraMatrix() const;
    float pixelScale(QVector3D pivot) const;
    bool poseBones = false, inFront = true, chain = false;
    QString paneName;
    std::function<void(View &, QPainter &)> overlayDraw;
    std::function<bool(View &, QEvent *)> toolEvent;
    void changeClip(int index);
    void changeClip(const Clip *clip);
    enum class SelectionTool { Point, Box, Lasso };
    SelectionTool selectionTool = SelectionTool::Point;
    bool editingMask = false, meshMask = true;
    QSet<int> selectedBones;
    std::function<void(QSet<int>, Qt::KeyboardModifiers, bool)> picked;
    std::function<void(bool)> drawing;
    void refreshMask();
    void setPreview(const Clip &clip, double time);
    struct JointLine {
        int joint;
        QLineF line;
        float depth;
    };
    std::vector<JointLine> projectedBones() const;
    bool bones = false, panTool = false;

  protected:
    bool event(QEvent *) override;
    void initializeGL() override;
    void paintGL() override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override {
        if (!editingMask)
            frame();
    }

  private:
    friend class ViewGrid;
    bool orthographic = false;
    std::function<void()> synchronize, sideNavigation;
    QPolygonF selectionShape() const;
    QSet<int> meshHits(const QPolygonF &shape, bool point);
    QSet<int> boneHits(const QPolygonF &shape, bool point) const;
    void paintSelection(QPainter &painter);
    void cancelGesture();
    bool draggingMask = false;
    QPolygonF stroke;
    QWidget *overlay;
    struct Mesh {
        GLuint vao = 0, vbo = 0, ibo = 0;
    };
    void clear();
    void upload();
    void renderMeshes(QOpenGLShaderProgram &shader, const QMatrix4x4 &vp, bool maskOnly = false);
    void prepareMaskBuffer();
    std::unique_ptr<QOpenGLFramebufferObject> maskBuffer;
    void drawGrid(const QMatrix4x4 &vp);
    void drawLines(const std::vector<QVector3D> &points, const QMatrix4x4 &vp, QVector4D color);
    std::shared_ptr<Scene> scene;
    std::vector<Mesh> meshes;
    std::vector<GLuint> textures;
    QOpenGLShaderProgram program, lines, floorProgram, pickProgram, outlineProgram;
    GLuint jointsBuffer = 0, jointsTexture = 0, lineVao = 0, lineVbo = 0;
    bool dirty = true, ready = false;
    float yaw = -26, pitch = 12, distance = 3, extent = 1, ground = 0;
    QVector3D clipOrigin, cameraAnchor;
    QVector3D target{0, 0.85f, 0};
    QPointF previous;
};
