#include "in_place.h"
#include "pose.h"
#include <cmath>
#include <set>
#include <algorithm>
#include <stdexcept>

int motionAnchor(const Scene &s, const Clip &clip) {
    if (s.hips >= 0)
        return s.hips;
    const auto joints = jointsOf(s);
    for (QString name : {"pelvis", "hips", "root", "rootmotion", "armature"})
        for (int j : s.order)
            if (s.nodes[j].name.section(':', -1).toLower() == name)
                return j;
    for (int j : s.order)
        if (joints.contains(j))
            return j;
    for (auto &ch : clip.channels)
        if (ch.path == Property::Translation)
            return ch.node;
    return s.order.empty() ? -1 : s.order.front();
}

Clip inPlace(const Scene &s, const Clip &source, int anchor, FixMode mode, QVector3D axes) {
    if (anchor < 0 || anchor >= int(s.nodes.size()) || axes.isNull())
        throw std::runtime_error("Select a motion source and at least one world axis.");
    if (!std::isfinite(source.duration) || source.duration <= 0 || source.duration > 3600)
        throw std::runtime_error("Choose a clip between zero and one hour long.");
    // Evaluate only a private skeleton. The live viewer and source curves must stay untouched.
    Scene rig;
    rig.nodes = s.nodes;
    rig.order = s.order;
    auto joints = jointsOf(s);
    QSet<int> path;
    int driver = anchor;
    for (int j = anchor; j >= 0; j = s.nodes[j].parent) {
        path.insert(j);
        if (joints.contains(j))
            driver = j;
    }
    // Move the armature as a unit when translation lives on an ancestor outside the skin.
    for (int j = driver; j >= 0; j = s.nodes[j].parent)
        for (auto &ch : source.channels)
            if (ch.node == j && ch.path == Property::Translation && ch.time.size() > 1) {
                auto v = ch.sample(ch.time.front());
                for (float t : ch.time)
                    if ((ch.sample(t) - v).length() > 1e-6f) {
                        driver = j;
                        break;
                    }
            }
    rig.evaluate(&source, 0);
    auto start = origin(rig.nodes[anchor].world);
    rig.evaluate(&source, source.duration);
    auto travel = origin(rig.nodes[anchor].world) - start;
    Clip output = source;
    output.start = 0;
    for (auto &ch : output.channels)
        for (float &t : ch.time)
            t -= source.start;
    std::set<float> times{0, source.duration};
    for (auto &ch : output.channels)
        if (path.contains(ch.node))
            for (float t : ch.time) {
                times.insert(t);
                if (ch.interpolation == "STEP" && t > .0001f)
                    times.insert(t - .0001f);
            }
    for (int k = 1; k < source.duration * 60; ++k)
        times.insert(k / 60.f);
    struct Key {
        QVector3D position;
        QMatrix4x4 parent;
    };
    auto sample = [&](float t) {
        auto pose = rig.sample(&source, t);
        rig.apply(pose);
        auto parent = parentWorld(rig, driver);
        bool ok = false;
        auto inverse = parent.inverted(&ok);
        if (!ok)
            throw std::runtime_error("The motion source has a singular parent transform.");
        auto offset =
            mode == FixMode::Lock ? origin(rig.nodes[anchor].world) - start : travel * (t / source.duration);
        return Key{pose[driver].position - inverse.mapVector(offset * axes), parent};
    };
    Channel corrected{driver, Property::Translation, "LINEAR"};
    auto append = [&](auto &&self, float a, float b, const Key &left, const Key &right, int depth) -> void {
        if (depth < 6 && b - a > .0001f) {
            auto mid = sample((a + b) * .5f);
            auto error = mid.parent.mapVector(mid.position - (left.position + right.position) * .5f);
            if (error.length() > 1e-5f * std::max(1.f, travel.length())) {
                self(self, a, (a + b) * .5f, left, mid, depth + 1);
                self(self, (a + b) * .5f, b, mid, right, depth + 1);
                return;
            }
        }
        putKey(corrected, b, QVector4D(right.position, 0));
    };
    float last = 0;
    auto left = sample(0);
    putKey(corrected, 0, QVector4D(left.position, 0));
    for (float t : times)
        if (t > last) {
            auto right = sample(t);
            append(append, last, t, left, right, 0);
            last = t;
            left = right;
        }
    std::erase_if(output.channels,
                  [&](auto &ch) { return ch.node == driver && ch.path == Property::Translation; });
    output.channels.push_back(std::move(corrected));
    return output;
}
