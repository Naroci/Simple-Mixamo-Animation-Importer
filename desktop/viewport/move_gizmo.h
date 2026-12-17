#pragma once
#include "view.h"
#include <QPainter>

enum class HandleShape { Arrow, Ring, Block, PlaneArrow };

struct MoveGizmo {
    QPointF origin;
    std::array<QPointF, 3> tips;
    QPolygonF planes[3];
    float unit = 0; // world distance represented by one full-length handle
    MoveGizmo(const View &view, QVector3D pivot, QQuaternion basis, HandleShape shape = HandleShape::Arrow,
              float sizeFactor = 1);
    int hit(QPointF pos) const;
    float displacement(int axis, QPointF drag) const;
    float scaleFactor(int axis, QPointF drag) const;
    float rotationDegrees(int axis, QPointF start, QPointF end) const;
    void draw(QPainter &p) const;

  private:
    std::array<QList<bool>, 3> rear;
    HandleShape shape;
    std::array<QPolygonF, 3> rings;
    std::array<float, 3> tipWeight{};
    int nearestRingSegment(int axis, QPointF point, double &distance) const;
    int labelSegment(int axis) const;
    float radiusPixels = 0;
    int depthHandle = -1;
};
