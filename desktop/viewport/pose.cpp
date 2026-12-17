#include "pose.h"
#include <cmath>
#include <algorithm>

QVector4D valueOf(const Pose &p, Property path) {
    if (path == Property::Rotation)
        return p.rotation.toVector4D();
    return QVector4D(path == Property::Translation ? p.position : p.scale, 0);
}
void setValue(Pose &p, Property path, QVector4D v) {
    if (path == Property::Rotation)
        p.rotation = QQuaternion(v).normalized();
    else if (path == Property::Translation)
        p.position = v.toVector3D();
    else
        p.scale = v.toVector3D();
}
QMatrix4x4 matrixOf(const Pose &p) {
    QMatrix4x4 m;
    m.translate(p.position);
    m.rotate(p.rotation);
    m.scale(p.scale);
    return m;
}
QVector3D origin(const QMatrix4x4 &m) { return m.column(3).toVector3D(); }
Pose decompose(const QMatrix4x4 &m) {
    Pose p;
    p.position = origin(m);
    QMatrix3x3 basis;
    for (int i = 0; i < 3; i++) {
        auto axis = m.column(i).toVector3D();
        p.scale[i] = axis.length();
        if (i == 0 && m.determinant() < 0)
            p.scale[i] *= -1;
        if (std::abs(p.scale[i]) > 1e-12)
            axis /= p.scale[i];
        for (int j = 0; j < 3; j++)
            basis(j, i) = axis[j];
    }
    p.rotation = QQuaternion::fromRotationMatrix(basis).normalized();
    return p;
}
QString nodeLabel(const Scene &s, int i) {
    const auto &name = s.nodes.at(i).name;
    return name.isEmpty() ? QString("Node %1").arg(i) : name;
}
QSet<int> jointsOf(const Scene &s) {
    QSet<int> joints;
    for (auto &skin : s.skins)
        for (int i : skin.joints)
            joints.insert(i);
    return joints;
}
QMatrix4x4 parentWorld(const Scene &s, int i) {
    int parent = s.nodes[i].parent;
    return parent < 0 ? QMatrix4x4() : s.nodes[parent].world;
}
bool limbTip(const Scene &s, int node) {
    int fore = s.nodes[node].parent;
    if (fore < 0 || s.nodes[fore].parent < 0)
        return false;
    auto name = s.nodes[node].name.toLower().section(':', -1);
    return name.contains("wrist") || name.endsWith("hand") || name.endsWith("foot") || name.contains("ankle");
}
float solveLimb(Scene &s, Poses &poses, int tip, QVector3D goal, QQuaternion orientation, float compensation,
                float poleAngle) {
    int mid = s.nodes[tip].parent;
    if (mid < 0 || s.nodes[mid].parent < 0)
        return -1;
    int root = s.nodes[mid].parent;
    auto a = origin(s.nodes[root].world), b = origin(s.nodes[mid].world), c = origin(s.nodes[tip].world);
    auto ab = b - a, bc = c - b;
    float l = ab.length(), r = bc.length(), d = (goal - a).length();
    if (std::min({l, r, d}) < 1e-8f)
        return (goal - c).length();
    auto axis = (goal - a) / d;
    float maxReach = (l + r) * .999999f;
    if (d > maxReach && compensation > 0) {
        auto offset = axis * std::min(d - maxReach, compensation * (l + r));
        a += offset;
        d -= offset.length();
        poses[root].position = parentWorld(s, root).inverted().map(a);
    }
    auto pole = ab - axis * QVector3D::dotProduct(ab, axis);
    if (pole.length() < l * 1e-5f) {
        pole = QVector3D::crossProduct(axis, {0, 1, 0});
        if (pole.length() < 1e-5f)
            pole = QVector3D::crossProduct(axis, {1, 0, 0});
    }
    pole = QQuaternion::fromAxisAndAngle(axis, poleAngle).rotatedVector(pole.normalized());
    d = std::clamp(d, std::min(maxReach, std::abs(l - r) + l * 1e-6f), maxReach);
    float along = (d * d + l * l - r * r) / (2 * d);
    auto elbow = a + axis * along + pole * std::sqrt(std::max(0.f, l * l - along * along));
    auto upper = QQuaternion::rotationTo(ab, elbow - a) * decompose(s.nodes[root].world).rotation;
    auto lower = QQuaternion::rotationTo(bc, a + axis * d - elbow) * decompose(s.nodes[mid].world).rotation;
    poses[root].rotation = decompose(parentWorld(s, root)).rotation.inverted() * upper;
    poses[mid].rotation = upper.inverted() * lower;
    poses[tip].rotation = lower.inverted() * orientation;
    s.apply(poses);
    return (origin(s.nodes[tip].world) - goal).length();
}
int keyAt(const Channel &ch, float t) {
    auto it = std::lower_bound(ch.time.begin(), ch.time.end(), t - 1e-5f);
    return it != ch.time.end() && std::abs(*it - t) < 1.1e-5f ? int(it - ch.time.begin()) : -1;
}
void eraseKey(Channel &ch, int i) {
    int stride = ch.interpolation == "CUBICSPLINE" ? 3 : 1;
    ch.time.erase(ch.time.begin() + i);
    ch.values.erase(ch.values.begin() + stride * i, ch.values.begin() + stride * (i + 1));
}
void putKey(Channel &ch, float time, QVector4D value) {
    int i = keyAt(ch, time);
    bool cubic = ch.interpolation == "CUBICSPLINE";
    if (i >= 0) {
        ch.values[cubic ? 3 * i + 1 : i] = value;
        return;
    }
    auto pos = std::lower_bound(ch.time.begin(), ch.time.end(), time);
    int idx = pos - ch.time.begin();
    ch.time.insert(pos, time);
    if (cubic)
        ch.values.insert(ch.values.begin() + 3 * idx, {QVector4D(), value, QVector4D()});
    else
        ch.values.insert(ch.values.begin() + idx, value);
}
