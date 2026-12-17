#pragma once
#include "scene.h"
using Poses = std::vector<Pose>;
QVector4D valueOf(const Pose &p, Property path);
void setValue(Pose &p, Property path, QVector4D value);
QMatrix4x4 matrixOf(const Pose &p);
QVector3D origin(const QMatrix4x4 &m);
Pose decompose(const QMatrix4x4 &m);
QString nodeLabel(const Scene &s, int node);
QSet<int> jointsOf(const Scene &s);
QMatrix4x4 parentWorld(const Scene &s, int i);
bool limbTip(const Scene &s, int node);
// Returns remaining distance to the requested goal after optional shoulder compensation.
float solveLimb(Scene &scene, Poses &poses, int tip, QVector3D goal, QQuaternion orientation,
                float compensation = 0, float poleAngle = 0);
void putKey(Channel &ch, float time, QVector4D value);
int keyAt(const Channel &ch, float time);
void eraseKey(Channel &ch, int index);
void ensureSpan(Clip &clip);

// Sparse corrections use additive position/scale and local quaternion deltas.
QVector4D correctionDelta(Property property, QVector4D original, QVector4D value);
Poses correctedPose(const Scene &scene, const Clip &source, const Clip &layer, float t);
Clip bakeCorrections(const Scene &scene, const Clip &source, const Clip &layer);
