#pragma once
#include "scene.h"
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <memory>

class View : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  public:
    explicit View(QWidget *parent = nullptr);
    ~View() override;
    void setScene(std::shared_ptr<Scene> loaded, bool fit);
    void setPose(int index, double seconds);
    void frame();
    void changeClip(int index);
    bool bones = false, panTool = false;

  protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeEvent(QResizeEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override { frame(); }

  private:
    QWidget *overlay;
    struct Mesh {
        GLuint vao = 0, vbo = 0, ibo = 0;
    };
    void clear();
    void upload();
    void drawGrid(const QMatrix4x4 &vp);
    void drawLines(const std::vector<QVector3D> &points, const QMatrix4x4 &vp, QVector4D color);
    std::shared_ptr<Scene> scene;
    std::vector<Mesh> meshes;
    std::vector<GLuint> textures;
    QOpenGLShaderProgram program, lines, floorProgram;
    GLuint jointsBuffer = 0, jointsTexture = 0, lineVao = 0, lineVbo = 0;
    bool dirty = true, ready = false;
    float yaw = -26, pitch = 12, distance = 3, extent = 1, ground = 0;
    QVector3D clipOrigin, cameraAnchor;
    QVector3D target{0, 0.85f, 0};
    QPointF previous;
};
