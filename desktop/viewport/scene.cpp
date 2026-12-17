#include "scene.h"
#include "pose.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace {
void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
QVector4D vector(QJsonValue value, QVector4D fallback = {}) {
    auto a = value.toArray();
    for (int i = 0; i < std::min(4, int(a.size())); ++i)
        fallback[i] = a[i].toDouble();
    return fallback;
}
QQuaternion quaternion(QVector4D v) { return {v.w(), v.x(), v.y(), v.z()}; }
struct Accessor {
    const uchar *data;
    int count, width, component, bytes, stride;
    bool normalized;
    double at(int row, int col) const {
        if (row < 0 || row >= count || col < 0 || col >= width)
            throw std::runtime_error("Invalid accessor index");
        const uchar *p = data + qsizetype(row) * stride + col * bytes;
        switch (component) {
        case 5126: {
            float v;
            std::memcpy(&v, p, 4);
            return v;
        }
        case 5125:
            return qFromLittleEndian<quint32>(p);
        case 5123:
            return qFromLittleEndian<quint16>(p) / (normalized ? 65535. : 1.);
        case 5121:
            return *p / (normalized ? 255. : 1.);
        default:
            throw std::runtime_error("Unsupported vertex component");
        }
    }
    QVector4D vec(int row) const {
        QVector4D v;
        for (int k = 0; k < std::min(width, 4); ++k)
            v[k] = at(row, k);
        return v;
    }
};
class Reader {
  public:
    QJsonObject doc;
    QByteArray file;
    qsizetype binary;
    explicit Reader(const QString &path) {
        QFile f(path);
        require(f.open(QIODevice::ReadOnly), "Cannot read preview");
        file = f.readAll();
        require(file.size() >= 28 && file.startsWith("glTF"), "Invalid GLB header");
        auto len = qFromLittleEndian<quint32>(file.constData() + 12);
        binary = 28ll + len;
        require(binary <= file.size(), "Invalid GLB chunks");
        doc = QJsonDocument::fromJson(QByteArray::fromRawData(file.constData() + 20, len)).object();
        require(!doc.isEmpty(), "Invalid GLB document");
    }
    QJsonObject item(const char *key, int i) const {
        auto a = doc.value(key).toArray();
        require(i >= 0 && i < a.size(), "Missing GLB resource");
        return a[i].toObject();
    }
    QByteArray view(int i) const {
        auto v = item("bufferViews", i);
        auto start = binary + v.value("byteOffset").toInteger();
        auto len = v.value("byteLength").toInteger();
        require(start >= binary && len >= 0 && start <= file.size() && len <= file.size() - start,
                "Invalid buffer view");
        return QByteArray::fromRawData(file.constData() + start, len);
    }
    Accessor accessor(int i) const {
        auto a = item("accessors", i);
        require(!a.contains("sparse"), "Sparse preview accessors are unsupported");
        auto index = a.value("bufferView").toInt(-1);
        auto v = item("bufferViews", index);
        auto raw = view(index);
        int c = a.value("componentType").toInt();
        int bytes = c == 5121 ? 1 : c == 5123 ? 2 : 4;
        QString type = a.value("type").toString();
        int width = type == "MAT4" ? 16 : type == "SCALAR" ? 1 : type.right(1).toInt();
        int stride = v.value("byteStride").toInt(bytes * width), count = a.value("count").toInt();
        auto offset = a.value("byteOffset").toInteger();
        require(offset >= 0 && count > 0 && width > 0 && stride >= bytes * width &&
                    offset + qint64(count - 1) * stride + bytes * width <= raw.size(),
                "Invalid vertex or animation buffer");
        return {reinterpret_cast<const uchar *>(raw.constData()) + offset,
                count,
                width,
                c,
                bytes,
                stride,
                a.value("normalized").toBool()};
    }
};
} // namespace

Scene Scene::read(const QString &path, bool allowSkeleton) {
    Reader r(path);
    Scene s;
    auto doc = r.doc;
    auto nodes = doc.value("nodes").toArray();
    s.nodes.resize(nodes.size());
    for (int i = 0; i < nodes.size(); ++i) {
        auto ob = nodes[i].toObject();
        auto &n = s.nodes[i];
        n.name = ob["name"].toString();
        auto name = n.name.section(':', -1);
        if (name.compare("Hips", Qt::CaseInsensitive) == 0 ||
            name.compare("mixamorigHips", Qt::CaseInsensitive) == 0)
            s.hips = i;
        n.rest.position = vector(ob["translation"]).toVector3D();
        n.rest.rotation = quaternion(vector(ob["rotation"], {0, 0, 0, 1}));
        n.rest.scale = vector(ob["scale"], {1, 1, 1, 0}).toVector3D();
        if (ob.contains("matrix")) {
            n.matrix = true;
            auto a = ob["matrix"].toArray();
            require(a.size() == 16, "Invalid node matrix");
            for (int j = 0; j < 16; ++j)
                n.local.data()[j] = a[j].toDouble();
            n.rest = decompose(n.local);
        }
        for (auto child : ob["children"].toArray())
            s.nodes.at(child.toInt()).parent = i;
    }
    for (int i = 0; i < nodes.size(); ++i)
        if (s.nodes[i].parent < 0)
            s.order.push_back(i);
    for (size_t k = 0; k < s.order.size(); ++k) {
        require(k < s.nodes.size(), "Cyclic skeleton");
        for (auto c : nodes[s.order[k]].toObject()["children"].toArray())
            s.order.push_back(c.toInt());
    }
    require(s.order.size() == s.nodes.size(), "Invalid node hierarchy");
    for (auto entry : doc["skins"].toArray()) {
        auto ob = entry.toObject();
        Skin skin;
        for (auto j : ob["joints"].toArray()) {
            require(j.toInt() >= 0 && j.toInt() < nodes.size(), "Invalid joint");
            skin.joints.push_back(j.toInt());
        }
        skin.inverseBind.resize(skin.joints.size());
        if (ob.contains("inverseBindMatrices")) {
            auto a = r.accessor(ob["inverseBindMatrices"].toInt());
            for (size_t i = 0; i < skin.joints.size(); ++i)
                for (int k = 0; k < 16; ++k)
                    skin.inverseBind[i].data()[k] = a.at(i, k);
        }
        s.skins.push_back(std::move(skin));
    }
    for (auto image : doc["images"].toArray()) {
        auto bytes = r.view(image.toObject()["bufferView"].toInt(-1));
        s.images.emplace_back(QImage::fromData(bytes).convertToFormat(QImage::Format_RGBA8888));
        require(!s.images.back().isNull(), "Cannot decode an embedded texture");
    }
    s.evaluate(-1, 0);
    QHash<QString, int> jointNames;
    for (auto &skin : s.skins)
        for (int j : skin.joints) {
            auto name = nodes[j].toObject()["name"].toString().section(':', -1).toLower();
            name.remove("mixamorig");
            jointNames.insert(name, j);
        }
    for (QString side : {"left", "right"}) {
        auto foot = jointNames.value(side + "foot", -1), toe = jointNames.value(side + "toebase", -1);
        if (foot >= 0 && toe >= 0)
            s.facing += (s.nodes[toe].world.column(3) - s.nodes[foot].world.column(3)).toVector3D();
    }
    for (int node = 0; node < nodes.size(); ++node) {
        auto ob = nodes[node].toObject();
        if (!ob.contains("mesh"))
            continue;
        auto mesh = r.item("meshes", ob["mesh"].toInt());
        for (auto prim : mesh["primitives"].toArray()) {
            auto p = prim.toObject(), attr = p["attributes"].toObject();
            require(p.value("mode").toInt(4) == 4, "Preview requires triangle meshes");
            Primitive part{};
            part.node = node;
            part.skin = ob.value("skin").toInt(-1);
            part.image = -1;
            part.color = {0.78f, 0.80f, 0.83f, 1};
            if (p.contains("material")) {
                auto material = r.item("materials", p["material"].toInt())["pbrMetallicRoughness"].toObject();
                part.color = vector(material["baseColorFactor"], {1, 1, 1, 1});
                if (material.contains("baseColorTexture")) {
                    auto tex = r.item("textures", material["baseColorTexture"].toObject()["index"].toInt());
                    part.image = tex["source"].toInt(-1);
                }
            }
            auto pos = r.accessor(attr["POSITION"].toInt(-1));
            part.vertices.resize(pos.count);
            for (int i = 0; i < pos.count; ++i) {
                auto &v = part.vertices[i];
                v.position = pos.vec(i).toVector3D();
            }
            auto attribute = [&](const char *name, auto assign) {
                if (!attr.contains(name))
                    return;
                auto a = r.accessor(attr[name].toInt());
                for (int i = 0; i < pos.count; ++i)
                    assign(part.vertices[i], a.vec(i));
            };
            attribute("NORMAL", [](Vertex &v, QVector4D a) { v.normal = a.toVector3D(); });
            attribute("TEXCOORD_0", [](Vertex &v, QVector4D a) { v.uv = a.toVector2D(); });
            attribute("JOINTS_0", [](Vertex &v, QVector4D a) { v.joints = a; });
            attribute("WEIGHTS_0", [](Vertex &v, QVector4D a) { v.weights = a; });
            if (p.contains("indices")) {
                auto a = r.accessor(p["indices"].toInt());
                part.indices.reserve(a.count);
                for (int i = 0; i < a.count; ++i) {
                    auto idx = quint32(a.at(i, 0));
                    require(idx < part.vertices.size(), "Invalid triangle");
                    part.indices.push_back(idx);
                }
            } else
                for (int i = 0; i < pos.count; ++i)
                    part.indices.push_back(i);
            s.parts.push_back(std::move(part));
        }
    }
    if (allowSkeleton && s.parts.empty() && s.skins.empty()) {
        Skin skeleton;
        for (int i : s.order) {
            skeleton.joints.push_back(i);
            skeleton.inverseBind.push_back(s.nodes[i].world.inverted());
        }
        s.skins.push_back(std::move(skeleton));
    }
    require((allowSkeleton && !s.nodes.empty()) || !s.parts.empty(), "No visible character mesh");
    s.measure();
    for (auto entry : doc["animations"].toArray()) {
        auto a = entry.toObject();
        Clip clip;
        float firstKey = std::numeric_limits<float>::max();
        size_t densest = 0;
        clip.name = a.value("name").toString(QString("Clip %1").arg(s.clips.size() + 1));
        for (auto value : a["channels"].toArray()) {
            auto ch = value.toObject(), target = ch["target"].toObject();
            QString path = target["path"].toString();
            if (path != "translation" && path != "scale" && path != "rotation")
                continue;
            Channel c;
            c.node = target["node"].toInt(-1);
            require(c.node >= 0 && c.node < nodes.size(), "Invalid animation target");
            c.path = path == "rotation" ? Property::Rotation
                     : path == "scale"  ? Property::Scale
                                        : Property::Translation;
            auto sampler = a["samplers"].toArray().at(ch["sampler"].toInt()).toObject();
            c.interpolation = sampler["interpolation"].toString("LINEAR");
            auto input = r.accessor(sampler["input"].toInt()), output = r.accessor(sampler["output"].toInt());
            require(output.count == input.count * (c.interpolation == "CUBICSPLINE" ? 3 : 1),
                    "Invalid animation samples");
            for (int i = 0; i < input.count; ++i)
                c.time.push_back(input.at(i, 0));
            for (int i = 0; i < output.count; ++i)
                c.values.push_back(output.vec(i));
            firstKey = std::min(firstKey, c.time.front());
            clip.duration = std::max(clip.duration, c.time.back());
            if (c.time.size() > std::max<size_t>(densest, 1)) {
                densest = c.time.size();
                float interval = (c.time.back() - c.time.front()) / (c.time.size() - 1);
                if (interval > 0.0001f && interval <= 0.1f)
                    clip.frameStep = interval;
            }
            clip.channels.push_back(std::move(c));
        }
        if (!clip.channels.empty()) {
            clip.start = firstKey;
            clip.duration -= firstKey;
        }
        s.clips.push_back(std::move(clip));
    }
    return s;
}

QVector4D Channel::sample(float t) const {
    auto upper = std::upper_bound(time.begin(), time.end(), t);
    int i = std::clamp(int(upper - time.begin()) - 1, 0, int(time.size()) - 1);
    bool cubic = interpolation == "CUBICSPLINE";
    auto a = values[cubic ? i * 3 + 1 : i];
    if (i + 1 == int(time.size()) || t <= time[i] || interpolation == "STEP")
        return a;
    float dt = time[i + 1] - time[i], f = (t - time[i]) / dt;
    auto b = values[cubic ? i * 3 + 4 : i + 1];
    if (cubic) {
        float f2 = f * f, f3 = f2 * f;
        return (2 * f3 - 3 * f2 + 1) * a + (f3 - 2 * f2 + f) * dt * values[i * 3 + 2] +
               (-2 * f3 + 3 * f2) * b + (f3 - f2) * dt * values[i * 3 + 3];
    }
    if (path == Property::Rotation) {
        auto q = QQuaternion::slerp(quaternion(a), quaternion(b), f);
        return {q.x(), q.y(), q.z(), q.scalar()};
    }
    return a * (1 - f) + b * f;
}
void Scene::evaluate(int clip, float seconds) {
    evaluate(clip >= 0 && clip < int(clips.size()) ? &clips[clip] : nullptr, seconds);
}
void Scene::evaluate(const Clip *clip, float seconds) { apply(sample(clip, seconds)); }
std::vector<Pose> Scene::sample(const Clip *clip, float seconds) const {
    std::vector<Pose> pose;
    pose.reserve(nodes.size());
    for (auto &n : nodes)
        pose.push_back(n.rest);
    if (clip) {
        for (auto &c : clip->channels) {
            if (c.time.empty())
                continue;
            auto v = c.sample(seconds + clip->start);
            if (c.path == Property::Rotation)
                pose[c.node].rotation = quaternion(v).normalized();
            else if (c.path == Property::Scale)
                pose[c.node].scale = v.toVector3D();
            else
                pose[c.node].position = v.toVector3D();
        }
    }
    return pose;
}
void Scene::apply(const std::vector<Pose> &pose) {
    for (int i : order) {
        auto &n = nodes[i];
        auto m = n.matrix && pose[i].position == n.rest.position && pose[i].rotation == n.rest.rotation &&
                         pose[i].scale == n.rest.scale
                     ? n.local
                     : matrixOf(pose[i]);
        n.world = n.parent < 0 ? m : nodes[n.parent].world * m;
    }
}

void Scene::measure() {
    if (parts.empty() && !nodes.empty()) {
        minimum = maximum = origin(nodes.front().world);
        for (auto &n : nodes)
            for (int k = 0; k < 3; k++) {
                minimum[k] = std::min(minimum[k], origin(n.world)[k]);
                maximum[k] = std::max(maximum[k], origin(n.world)[k]);
            }
        return;
    }
    bool first = true;
    for (const auto &part : parts) {
        std::vector<QMatrix4x4> palette;
        if (part.skin >= 0) {
            const auto &skin = skins.at(part.skin);
            for (size_t j = 0; j < skin.joints.size(); ++j)
                palette.push_back(nodes[skin.joints[j]].world * skin.inverseBind[j]);
        }
        for (const auto &v : part.vertices) {
            QVector3D world;
            float weight = 0;
            for (int j = 0; j < 4 && !palette.empty(); ++j) {
                if (v.weights[j] <= 0)
                    continue;
                world += palette.at(int(v.joints[j])).map(v.position) * v.weights[j];
                weight += v.weights[j];
            }
            world = weight > 0 ? world / weight : nodes[part.node].world.map(v.position);
            if (first) {
                minimum = maximum = world;
                first = false;
            }
            for (int k = 0; k < 3; ++k) {
                minimum[k] = std::min(minimum[k], world[k]);
                maximum[k] = std::max(maximum[k], world[k]);
            }
        }
    }
}
