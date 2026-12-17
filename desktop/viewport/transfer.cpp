#include <QIODevice>
#include "transfer.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <set>
namespace {
QSet<int> rigid(const Scene &s) {
    QSet<int> result;
    for (auto &p : s.parts)
        if (p.skin < 0)
            result.insert(p.node);
    return result;
}
QString normalized(QString n) {
    n = n.section(':', -1).toLower();
    static QRegularExpression punctuation("[^a-z0-9]");
    return n.remove("mixamorig").remove(punctuation);
}
int unique(const Scene &s, const QSet<int> &ids, QString name, bool fuzzy = false) {
    if (name.isEmpty())
        return -1;
    int result = -1;
    for (int i : ids)
        if (fuzzy ? normalized(s.nodes[i].name) == normalized(name) : s.nodes[i].name == name) {
            if (result >= 0)
                return -1;
            result = i;
        }
    return result;
}
struct Bounds {
    QVector3D lo, hi;
    bool set = false;
    QVector3D center() const { return (lo + hi) * .5f; }
    float length() const { return hi.z() - lo.z(); }
};
Bounds bounds(const Scene &s, int node) {
    Bounds b;
    for (auto &p : s.parts)
        if (p.node == node)
            for (auto &v : p.vertices) {
                auto x = s.nodes[node].world.map(v.position);
                if (!b.set) {
                    b.lo = b.hi = x;
                    b.set = true;
                }
                for (int i = 0; i < 3; ++i) {
                    b.lo[i] = std::min(b.lo[i], x[i]);
                    b.hi[i] = std::max(b.hi[i], x[i]);
                }
            }
    return b;
}
using Worlds = std::vector<QMatrix4x4>;
Worlds worlds(const Scene &s) {
    Worlds out;
    for (auto &n : s.nodes)
        out.push_back(n.world);
    return out;
}
} // namespace
Transfer::Transfer(Scene &a, Scene &b) : from(a), to(b) {
    sources = jointsOf(from);
    sources.unite(rigid(from));
    for (auto &c : from.clips)
        for (auto &ch : c.channels)
            sources.insert(ch.node);
    parts = rigid(to);
    destinations = jointsOf(to) | parts;
    usp = unique(from, sources, "Bone_Lefthand") >= 0 && unique(from, sources, "Bone_Righthand") >= 0 &&
          unique(from, sources, "Bone02") >= 0 && unique(to, destinations, "R_wrist_027") >= 0;
    from.evaluate(-1, 0);
    to.evaluate(-1, 0);
    from.measure();
    to.measure();
    float h = (from.maximum - from.minimum).length();
    if (h > 1e-6 && (to.maximum - to.minimum).length() > 0)
        scale = (to.maximum - to.minimum).length() / h;
    if (usp) {
        arms = mirror = true;
        // Ratio of the calibrated P8 slide length to the USP slide's weighted extent.
        scale = 3.0312555f;
        for (int i = 0; i < int(from.clips.size()); ++i)
            if (from.clips[i].name == "Idle_Unsil")
                sourceClip = i;
    }
    match();
    calibrate(nullptr, -1, 0);
}
void Transfer::match() {
    auto previous = std::move(pairs);
    pairs.clear();
    QSet<int> used, seen;
    for (auto &p : previous)
        if (p.locked)
            used.insert(p.target);
    auto add = [&](int i, QString role, int j) {
        if (i < 0 || seen.contains(i))
            return;
        seen.insert(i);
        Pairing row{i, used.contains(j) ? -1 : j, role};
        for (auto &p : previous)
            if (p.source == i && p.locked) {
                row.target = p.target;
                row.locked = true;
            }
        used.insert(row.target);
        pairs.push_back(row);
    };
    if (arms && usp) {
        auto propose = [&](QString driver, QString name, QString role) {
            add(unique(from, sources, driver), role, unique(to, destinations, name));
        };
        propose("Bone_Lefthand", "R_wrist_027", "Grip hand");
        propose("Bone_Righthand", "L_wrist_04", "Support hand");
        propose("Bone02", "Body", "Weapon body");
        propose("Bone54", "Schlitten", "Slide");
        propose("Bone58", "Magazine", "Magazine");
        propose("Bone56", "", "Suppressor");
        propose("Bone25", "Trigger", "Trigger");
        QStringList fingers = {"thumb", "point", "middle", "ring", "pink"};
        const int first[2][5] = {{5, 21, 17, 13, 9}, {27, 31, 35, 39, 43}};
        for (int side : {0, 1})
            for (int f = 0; f < 5; f++)
                for (int k = 0; k < 3; k++) {
                    auto prefix = (side ? "L_" : "R_") + fingers[f] + QString::number(k + 1) + "_";
                    int j = -1;
                    for (int id : destinations)
                        if (to.nodes[id].name.startsWith(prefix)) {
                            if (j >= 0) {
                                j = -1;
                                break;
                            }
                            j = id;
                        }
                    add(unique(from, sources, QString("Bone%1").arg(first[side][f] + k, 2, 10, QChar('0'))),
                        "Finger", j);
                }
    }
    for (int i : from.order)
        if (sources.contains(i)) {
            auto name = from.nodes[i].name;
            int j = unique(to, destinations, name);
            if (j < 0 && unique(from, sources, name, true) == i)
                j = unique(to, destinations, name, true);
            add(i, "Bone", j);
        }
}
void Transfer::calibrate(Scene *model, int clip, float seconds) {
    reference = to.sample(nullptr, 0);
    if (!model)
        return;
    if (model == &to) {
        reference = to.sample(clip < 0 ? nullptr : &to.clips.at(clip), seconds);
        return;
    }
    model->evaluate(clip, seconds);
    auto joints = jointsOf(*model);
    auto meshes = rigid(*model);
    to.apply(reference);
    auto before = worlds(to);
    auto a = bounds(to, unique(to, parts, "Body")), b = bounds(*model, unique(*model, meshes, "Body"));
    QMatrix4x4 fit;
    if (a.length() > 1e-6 && b.length() > 1e-6) {
        fit.translate(b.center());
        fit.rotate(180, 0, 1, 0);
        fit.scale(b.length() / a.length());
        fit.translate(-a.center());
    }
    int count = 0;
    for (int j : to.order) {
        auto parent = parentWorld(to, j);
        if (destinations.contains(j)) {
            int i = unique(*model, joints, to.nodes[j].name);
            if (parts.contains(j) && a.set && b.set)
                reference[j] = decompose(parent.inverted() * fit * before[j]);
            else if (i >= 0) {
                reference[j] = decompose(parent.inverted() * model->nodes[i].world);
                count++;
            } else if (parts.contains(j)) {
                int mesh = unique(*model, meshes, to.nodes[j].name);
                if (mesh >= 0)
                    reference[j] = decompose(parent.inverted() * model->nodes[mesh].world);
            }
        }
        to.nodes[j].world = parent * matrixOf(reference[j]);
    }
    if (!count)
        throw std::runtime_error("The reference has no matching target joints.");
}
TransferResult Transfer::bake(int index) {
    auto &src = from.clips.at(index);
    TransferResult result;
    auto &clip = result.clip;
    clip.name = src.name;
    clip.duration = src.duration;
    clip.frameStep = std::min(1.f / 60, src.frameStep);
    from.evaluate(sourceClip, sourceTime);
    auto rest = worlds(from);
    auto base = reference;
    for (auto [i, offset] : offsets.asKeyValueRange()) {
        base[i].position += offset.position;
        base[i].rotation *= offset.rotation;
        base[i].scale *= offset.scale;
    }
    to.apply(base);
    auto bind = worlds(to);
    QMap<int, int> drivers;
    int body = -1, grip = -1;
    for (auto &p : pairs)
        if (p.target >= 0) {
            if (drivers.contains(p.target))
                throw std::runtime_error("Two tracks drive the same target.");
            drivers[p.target] = p.source;
            if (p.role == "Weapon body" && parts.contains(p.target))
                body = p.target;
            if (p.role == "Grip hand" && limbTip(to, p.target))
                grip = p.target;
        }
    if (arms && usp) {
        // A disconnected finger must not rotate against an unresolved wrist.
        for (auto &pair : pairs)
            if (pair.role == "Finger" && pair.target >= 0) {
                int j = pair.target;
                while (j >= 0 && !limbTip(to, j))
                    j = to.nodes[j].parent;
                if (j >= 0 && !drivers.contains(j))
                    drivers.remove(pair.target);
            }
    }
    auto reflect = [&](QQuaternion q) { return mirror ? QQuaternion(q.scalar(), q.x(), -q.y(), -q.z()) : q; };
    auto motion = [&](QVector3D v) {
        if (mirror)
            v.setX(-v.x());
        return v * scale;
    };
    auto delta = [&](int i) {
        return reflect(decompose(from.nodes[i].world).rotation * decompose(rest[i]).rotation.inverted());
    };
    auto shift = [&](int i) { return motion(origin(from.nodes[i].world) - origin(rest[i])); };
    auto solve = [&](float time, float &error) {
        from.evaluate(index, time);
        Poses pose = base;
        to.apply(pose);
        for (int j : to.order) {
            int i = drivers.value(j, -1);
            if (parts.contains(j) && (body >= 0 || i >= 0)) {
                // Move rigid receivers as one assembly. Apply each part's local travel only once.
                int pivot = body < 0 ? j : (grip >= 0 ? grip : body);
                int driver = drivers[pivot];
                auto turn = delta(driver);
                auto pos = origin(bind[pivot]) + shift(driver) +
                           turn.rotatedVector(origin(bind[j]) - origin(bind[pivot]));
                auto world = decompose(bind[j]);
                if (body >= 0 && j != body && i >= 0) {
                    int owner = drivers[body];
                    auto a = rest[owner], b = from.nodes[owner].world;
                    auto ref = decompose(a.inverted() * rest[i]),
                         now = decompose(b.inverted() * from.nodes[i].world);
                    auto basis = decompose(a).rotation;
                    auto relative =
                        reflect(basis * now.rotation * ref.rotation.inverted() * basis.inverted());
                    pos += turn.rotatedVector(motion(a.mapVector(now.position - ref.position)));
                    world.rotation = relative * world.rotation;
                }
                world.position = pos;
                world.rotation = turn * world.rotation;
                pose[j] = decompose(parentWorld(to, j).inverted() * matrixOf(world));
            } else if (i >= 0) {
                auto rotation = delta(i) * decompose(bind[j]).rotation;
                if (arms && limbTip(to, j)) {
                    auto goal = origin(bind[j]) + shift(i);
                    error = std::max(error, solveLimb(to, pose, j, goal, rotation, shoulder));
                } else {
                    // Source world deltas include unpaired intermediate joints. Retain target segment
                    // lengths.
                    auto parent = parentWorld(to, j);
                    pose[j].rotation = (decompose(parent).rotation.inverted() * rotation).normalized();
                    int ancestor = to.nodes[j].parent;
                    while (ancestor >= 0 && !drivers.contains(ancestor))
                        ancestor = to.nodes[ancestor].parent;
                    if (ancestor < 0 && (!arms || !usp))
                        pose[j].position = parent.inverted().map(origin(bind[j]) + shift(i));
                }
            }
            to.nodes[j].world = parentWorld(to, j) * matrixOf(pose[j]);
        }
        return pose;
    };
    std::set<float> times{0, src.duration};
    if (!std::isfinite(src.duration) || src.duration > 3600)
        throw std::runtime_error("Clip exceeds the one-hour transfer limit.");
    for (int k = 1; k < 60 * src.duration; k++)
        times.insert(k / 60.f);
    for (auto &ch : src.channels)
        for (float t : ch.time)
            times.insert(std::clamp(t - src.start, 0.f, src.duration));
    if (times.size() * destinations.size() > 8000000)
        throw std::runtime_error("Too many samples to bake this clip.");
    for (int j : to.order)
        if (destinations.contains(j))
            for (auto path : {Property::Rotation, Property::Translation, Property::Scale})
                clip.channels.push_back({j, path, "LINEAR"});
    // Refine where interpolated local curves would lose contact or drift apart.
    // Include both hands and all rigid parts, even those with no independent driver.
    auto monitored = parts;
    for (auto j : drivers.keys())
        if (arms && limbTip(to, j))
            monitored.insert(j);
    if (!monitored.empty()) {
        auto refine = [&](auto &&self, float a, float b, const Poses &start, const Poses &end,
                          int depth) -> void {
            if (depth >= 4 || b - a < .0001f)
                return;
            float mid = (a + b) * .5f, dummy = 0;
            auto exact = solve(mid, dummy);
            auto expected = worlds(to);
            Poses lerp = start;
            for (int j : to.order) {
                lerp[j].position = (start[j].position + end[j].position) * .5f;
                lerp[j].rotation = QQuaternion::slerp(start[j].rotation, end[j].rotation, .5f);
                lerp[j].scale = (start[j].scale + end[j].scale) * .5f;
            }
            to.apply(lerp);
            for (int j : monitored)
                if ((origin(expected[j]) - origin(to.nodes[j].world)).length() > .001f) {
                    if (times.size() * destinations.size() > 8000000)
                        throw std::runtime_error("Too many samples to refine this motion.");
                    times.insert(mid);
                    self(self, a, mid, start, exact, depth + 1);
                    self(self, mid, b, exact, end, depth + 1);
                    break;
                }
        };
        float prev = 0, error = 0;
        auto start = solve(0, error);
        for (float t : times)
            if (t > prev) {
                auto end = solve(t, error);
                refine(refine, prev, t, start, end, 0);
                prev = t;
                start = std::move(end);
            }
    }
    float last = -1;
    bool warning = false;
    for (float t : times) {
        if (t - last < 1e-5f && t != src.duration)
            continue;
        float error = 0;
        auto p = solve(t, error);
        if (error > 1e-3f) {
            if (!warning)
                result.issues.push_back({t, t, error, t});
            auto &issue = result.issues.back();
            issue.end = t;
            if (error > issue.peak) {
                issue.time = t;
                issue.peak = error;
            }
        }
        warning = error > 1e-3f;
        for (auto &ch : clip.channels) {
            auto value = valueOf(p[ch.node], ch.path);
            if (!std::isfinite(value.lengthSquared()))
                throw std::runtime_error("Invalid transform in the mapping.");
            if (ch.path == Property::Rotation && !ch.values.empty() &&
                QVector4D::dotProduct(ch.values.back(), value) < 0)
                value = -value;
            putKey(ch, t, value);
        }
        last = t;
    }
    for (auto &ch : clip.channels) {
        if (ch.values.size() > 2 && std::all_of(ch.values.begin(), ch.values.end(), [&](auto v) {
                return (v - ch.values.front()).length() < 1.e-6f;
            })) {
            ch.time = {0, src.duration};
            ch.values = {ch.values.front(), ch.values.front()};
        }
    }
    std::erase_if(clip.channels, [&](auto &ch) {
        return ch.values.size() <= 2 && !drivers.contains(ch.node) &&
               std::all_of(ch.values.begin(), ch.values.end(), [&](auto v) {
                   return (v - valueOf(to.nodes[ch.node].rest, ch.path)).length() < 1e-6f;
               });
    });
    return result;
}
QString Transfer::signature() const {
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    for (const auto *s : {&from, &to}) {
        stream << quint32(s->nodes.size());
        for (auto &n : s->nodes)
            stream << n.name << n.parent << matrixOf(n.rest);
        for (auto &skin : s->skins)
            for (int k = 0; k < int(skin.joints.size()); k++)
                stream << skin.joints[k]
                       << (k < int(skin.inverseBind.size()) ? skin.inverseBind[k] : QMatrix4x4());
        for (auto &p : s->parts)
            if (p.skin < 0) {
                stream << p.node << quint32(p.vertices.size());
                for (auto &v : p.vertices)
                    stream << v.position;
            }
    }
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}
QJsonObject Transfer::save() const {
    QJsonArray rows, poses;
    for (auto &r : pairs)
        rows.append(QJsonArray{r.source, r.target, r.locked});
    for (int i = 0; i < int(reference.size()); ++i) {
        auto p = reference[i];
        auto d = offsets.value(i);
        p.position += d.position;
        p.rotation *= d.rotation;
        p.scale *= d.scale;
        poses.append(QJsonArray{p.position.x(), p.position.y(), p.position.z(), p.rotation.scalar(),
                                p.rotation.x(), p.rotation.y(), p.rotation.z(), p.scale.x(), p.scale.y(),
                                p.scale.z()});
    }
    return {{"signature", signature()},
            {"version", 1},
            {"arms", arms},
            {"mirror", mirror},
            {"scale", scale},
            {"shoulder", shoulder},
            {"hold", sourceClip < 0 ? QString() : from.clips[sourceClip].name},
            {"time", sourceTime},
            {"pairs", rows},
            {"reference", poses}};
}
bool Transfer::restore(const QJsonObject &data) {
    if (data["version"].toInt() != 1 || data["signature"].toString() != signature())
        return false;
    Transfer draft(from, to);
    draft.arms = data["arms"].toBool();
    draft.mirror = data["mirror"].toBool();
    draft.scale = data["scale"].toDouble();
    draft.shoulder = data["shoulder"].toDouble();
    if (draft.scale <= 0 || draft.scale > 1e6 || draft.shoulder < 0 || draft.shoulder > 1)
        return false;
    draft.sourceClip = -1;
    auto hold = data["hold"].toString();
    if (!hold.isEmpty()) {
        for (int i = 0; i < int(from.clips.size()); ++i)
            if (from.clips[i].name == hold)
                draft.sourceClip = i;
        if (draft.sourceClip < 0)
            return false;
    }
    draft.sourceTime = data["time"].toDouble();
    draft.match();
    QSet<int> seen, used;
    for (auto row : data["pairs"].toArray()) {
        auto a = row.toArray();
        if (a.size() != 3)
            return false;
        int i = a[0].toInt(-2), j = a[1].toInt(-2);
        if (!sources.contains(i) || seen.contains(i) ||
            (j != -1 && (!destinations.contains(j) || used.contains(j))))
            return false;
        seen.insert(i);
        used.insert(j);
        for (auto &p : draft.pairs)
            if (p.source == i) {
                p.target = j;
                p.locked = a[2].toBool();
            }
    }
    if (seen != sources)
        return false;
    auto poses = data["reference"].toArray();
    if (poses.size() != int(reference.size()))
        return false;
    for (int i = 0; i < poses.size(); ++i) {
        auto a = poses[i].toArray();
        if (a.size() != 10)
            return false;
        float v[10];
        for (int k = 0; k < 10; ++k) {
            v[k] = a[k].toDouble();
            if (!a[k].isDouble() || !std::isfinite(v[k]))
                return false;
        }
        auto &p = draft.reference[i];
        p.position = {v[0], v[1], v[2]};
        p.rotation = QQuaternion(v[3], v[4], v[5], v[6]).normalized();
        p.scale = {v[7], v[8], v[9]};
        if (p.rotation.isNull())
            return false;
    }
    arms = draft.arms;
    mirror = draft.mirror;
    scale = draft.scale;
    shoulder = draft.shoulder;
    sourceClip = draft.sourceClip;
    sourceTime = draft.sourceTime;
    pairs = std::move(draft.pairs);
    reference = std::move(draft.reference);
    offsets.clear();
    return true;
}
