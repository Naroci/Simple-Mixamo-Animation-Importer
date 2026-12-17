#include "scene.h"
#include "pose.h"
#include <bit>
#include <set>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonObject>
#include <QtEndian>
#include <algorithm>
#include <stdexcept>

namespace {
// Holding the endpoint outside a sparse channel's keys also applies to cubic curves.
void extendEndpoints(Channel &ch, float duration) {
    const bool cubic = ch.interpolation == "CUBICSPLINE";
    if (ch.time.front() > 0) {
        auto first = ch.values[cubic ? 1 : 0];
        ch.time.insert(ch.time.begin(), 0);
        if (cubic) {
            ch.values.front() = {};
            ch.values.insert(ch.values.begin(), {QVector4D(), first, QVector4D()});
        } else
            ch.values.insert(ch.values.begin(), first);
    }
    if (ch.time.back() < duration) {
        auto last = ch.values[ch.values.size() - (cubic ? 2 : 1)];
        ch.time.push_back(duration);
        if (cubic) {
            ch.values.back() = {};
            ch.values.insert(ch.values.end(), {QVector4D(), last, QVector4D()});
        } else
            ch.values.push_back(last);
    }
}
Channel synchronized(const Channel &src, const Clip &from, float duration) {
    Channel ch = src;
    if (duration == 0 || from.duration == 0) {
        ch.values = {src.sample(from.start)};
        ch.time = {0};
        ch.interpolation = "STEP";
    } else {
        const float scale = duration / from.duration;
        for (float &t : ch.time)
            t = std::clamp((t - from.start) * scale, 0.f, duration);
        if (ch.interpolation == "CUBICSPLINE") {
            for (size_t i = 0; i < ch.time.size(); ++i) {
                ch.values[3 * i] /= scale;
                ch.values[3 * i + 2] /= scale;
            }
        }
    }
    extendEndpoints(ch, duration);
    return ch;
}
void appendWord(QByteArray &bytes, quint32 value) {
    value = qToLittleEndian(value);
    bytes.append(reinterpret_cast<const char *>(&value), 4);
}
void appendFloat(QByteArray &bytes, float value) { appendWord(bytes, std::bit_cast<quint32>(value)); }
} // namespace

void ensureSpan(Clip &clip) {
    std::erase_if(clip.channels, [](const Channel &ch) { return ch.time.empty(); });
    if (!clip.channels.empty())
        extendEndpoints(clip.channels.front(), clip.duration);
}

Clip combineClips(const std::vector<Clip> &clips, int base, const std::vector<MotionLayer> &layers) {
    const auto &basis = clips.at(base);
    Clip result;
    result.duration = basis.duration;
    result.frameStep = basis.frameStep;
    // Assign ownership by joint. Missing local channels on a chosen joint use its rest pose.
    QHash<int, int> owner;
    for (const auto &layer : layers)
        for (int joint : layer.joints)
            owner[joint] = layer.clip;
    QSet<int> sources{base};
    for (int source : owner)
        sources.insert(source);
    auto indices = sources.values();
    std::sort(indices.begin(), indices.end());
    for (int source : indices)
        for (const auto &ch : clips.at(source).channels)
            if (owner.value(ch.node, base) == source)
                result.channels.push_back(synchronized(ch, clips[source], result.duration));
    return result;
}

// Transfer exactly the preview's curves to the existing GLB writer.
QJsonArray writeClipTracks(QIODevice &output, const Clip &clip) {
    QJsonArray tracks;
    for (const auto &ch : clip.channels) {
        const bool rotation = ch.path == Property::Rotation;
        const int width = rotation ? 4 : 3;
        QByteArray bytes;
        bytes.reserve(4 * (ch.time.size() + ch.values.size() * width));
        for (float t : ch.time)
            appendFloat(bytes, t);
        for (const auto &v : ch.values)
            for (int k = 0; k < width; ++k)
                appendFloat(bytes, v[k]);
        if (output.write(bytes) != bytes.size())
            throw std::runtime_error("Cannot stage the combined animation");
        const QString path = rotation                           ? "rotation"
                             : ch.path == Property::Translation ? "translation"
                                                                : "scale";
        tracks.append(QJsonObject{{"node", ch.node},
                                  {"path", path},
                                  {"keys", qint64(ch.time.size())},
                                  {"interpolation", ch.interpolation}});
    }
    return tracks;
}

QVector4D correctionDelta(Property property, QVector4D original, QVector4D value) {
    if (property == Property::Rotation)
        return (QQuaternion(original).inverted() * QQuaternion(value)).normalized().toVector4D();
    return value - original;
}
namespace {
QVector4D corrected(Property property, QVector4D original, QVector4D offset) {
    if (property == Property::Rotation)
        return (QQuaternion(original).normalized() * QQuaternion(offset).normalized())
            .normalized()
            .toVector4D();
    return original + offset;
}
} // namespace
Poses correctedPose(const Scene &scene, const Clip &source, const Clip &layer, float t) {
    auto p = scene.sample(&source, t);
    for (auto &ch : layer.channels)
        if (!ch.time.empty()) {
            auto &joint = p.at(ch.node);
            setValue(joint, ch.path, corrected(ch.path, valueOf(joint, ch.path), ch.sample(t)));
        }
    return p;
}
Clip bakeCorrections(const Scene &scene, const Clip &source, const Clip &layer) {
    Clip out = source;
    out.name = layer.name;
    out.frameStep = layer.frameStep;
    for (auto &delta : layer.channels) {
        if (delta.time.empty())
            continue;
        auto found = std::find_if(out.channels.begin(), out.channels.end(),
                                  [&](auto &c) { return c.node == delta.node && c.path == delta.path; });
        Channel ch{delta.node, delta.path, "LINEAR"};
        std::set<float> times{0, layer.duration};
        auto add = [&](const Channel &c) {
            for (auto t : c.time) {
                times.insert(t);
                if (c.interpolation == "STEP" && t > .0001f)
                    times.insert(t - .0001f);
            }
        };
        add(delta);
        if (found != out.channels.end())
            add(*found);
        float step = std::min(1.f / 60, layer.frameStep);
        for (int k = 1; k * step < layer.duration; k++)
            times.insert(k * step);
        for (float t : times) {
            auto v = found == out.channels.end() ? valueOf(scene.nodes.at(ch.node).rest, ch.path)
                                                 : found->sample(t);
            auto value = corrected(ch.path, v, delta.sample(t));
            if (ch.path == Property::Rotation && !ch.values.empty() &&
                QVector4D::dotProduct(ch.values.back(), value) < 0)
                value = -value;
            putKey(ch, t, value);
        }
        if (found == out.channels.end())
            out.channels.push_back(std::move(ch));
        else
            *found = std::move(ch);
    }
    return out;
}
