#pragma once
#include <QByteArray>
#include <QImage>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QVector2D>
#include <QVector4D>
#include <QString>
#include <QSet>
#include <vector>

struct Pose {
    QVector3D position, scale{1, 1, 1};
    QQuaternion rotation;
};
struct Node {
    QString name;
    Pose rest;
    QMatrix4x4 local, world;
    bool matrix = false;
    int parent = -1;
};
struct Skin {
    std::vector<int> joints;
    std::vector<QMatrix4x4> inverseBind;
};
struct Vertex {
    QVector3D position, normal;
    QVector2D uv;
    QVector4D joints, weights;
};
struct Primitive {
    int node, skin, image;
    QVector4D color;
    std::vector<Vertex> vertices;
    std::vector<quint32> indices;
};
enum class Property { Rotation, Translation, Scale };
struct Channel {
    int node;
    Property path;
    QString interpolation;
    std::vector<float> time;
    std::vector<QVector4D> values;
    QVector4D sample(float seconds) const;
};
struct Clip {
    QString name;
    float duration = 0, start = 0, frameStep = 1.f / 30.f;
    std::vector<Channel> channels;
};
struct MotionLayer {
    int clip;
    QSet<int> joints;
};
Clip combineClips(const std::vector<Clip> &clips, int base, const std::vector<MotionLayer> &layers);
class QJsonArray;
class QIODevice;
QJsonArray writeClipTracks(QIODevice &output, const Clip &clip);

class Scene {
  public:
    static Scene read(const QString &file, bool allowSkeleton = false);
    int hips = -1;
    QVector3D facing;
    void measure();
    std::vector<Pose> sample(const Clip *clip, float seconds) const;
    void apply(const std::vector<Pose> &pose);
    void evaluate(int clip, float seconds);
    void evaluate(const Clip *clip, float seconds);
    std::vector<Node> nodes;
    std::vector<int> order;
    std::vector<Skin> skins;
    std::vector<Primitive> parts;
    std::vector<QImage> images;
    std::vector<Clip> clips;
    QVector3D minimum, maximum;
};
