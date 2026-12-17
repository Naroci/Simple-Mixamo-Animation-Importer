#include "transfer.h"
#include <QDebug>
#include <cmath>

static void check(bool passed, const char *reason) {
    if (!passed)
        qFatal("%s", reason);
}
static Scene chain(QStringList names) {
    Scene s;
    Skin skin;
    for (auto name : names) {
        int i = s.nodes.size();
        Node n;
        n.name = name;
        n.parent = i - 1;
        if (i)
            n.rest.position = {0, 1, 0};
        s.nodes.push_back(n);
        s.order.push_back(i);
        skin.joints.push_back(i);
        skin.inverseBind.emplace_back();
    }
    s.skins.push_back(skin);
    s.evaluate(-1, 0);
    return s;
}
int main() {
    auto src = chain({"mixamorig:Hips", "Helper", "Wrist", "Bone04", "Bone 04"});
    auto dst = chain({"Hips", "Wrist", "Extra", "Bone04"});
    Clip base;
    base.duration = 1;
    base.name = "Source";
    auto q = [](float a) { return QQuaternion::fromAxisAndAngle(0, 0, 1, a).toVector4D(); };
    base.channels = {{0, Property::Translation, "LINEAR", {0, 1}, {{0, 0, 0, 0}, {2, 0, 0, 0}}},
                     {1, Property::Rotation, "LINEAR", {0, 1}, {q(0), q(90)}},
                     {2, Property::Rotation, "LINEAR", {0, 1}, {q(0), q(30)}}};
    src.clips.push_back(base);
    Transfer mapping(src, dst);
    mapping.scale = 1;
    check(mapping.pairs[0].target == 0 && mapping.pairs[1].target == -1 && mapping.pairs[2].target == 1,
          "Partial mapping");
    check(mapping.pairs[3].target == 3 && mapping.pairs[4].target == -1, "Name collision");
    auto result = mapping.bake(0);
    dst.evaluate(&result.clip, 1);
    check((origin(dst.nodes[0].world) - QVector3D(2, 0, 0)).length() < .0001, "Root displacement");
    check((decompose(dst.nodes[1].world).rotation.toVector4D() - q(120)).length() < .0001,
          "Missing intermediate");
    check((dst.nodes[2].world.map(QVector3D()) - dst.nodes[1].world.map(QVector3D(0, 1, 0))).length() < .0001,
          "Extra target must follow parent");
    mapping.pairs[1].target = 2;
    mapping.pairs[1].locked = true;
    mapping.match();
    check(mapping.pairs[1].target == 2, "Lost manual match");
    mapping.pairs[1].target = 1;
    bool refused = false;
    try {
        mapping.bake(0);
    } catch (const std::exception &) {
        refused = true;
    }
    check(refused, "Duplicate receiver not rejected");

    Clip layer;
    layer.duration = 1;
    layer.name = "Corrected";
    auto middle = correctionDelta(Property::Rotation, q(45), q(65));
    layer.channels = {{1, Property::Rotation, "LINEAR", {0, .5, 1}, {q(0), middle, q(0)}}};
    auto baked = bakeCorrections(src, base, layer);
    check(baked.channels[0].values == base.channels[0].values &&
              baked.channels[2].time == base.channels[2].time,
          "Untouched tracks changed");
    for (float t : {0.f, .25f, .5f, .775f, 1.f}) {
        auto live = correctedPose(src, base, layer, t), saved = src.sample(&baked, t);
        check((live[1].rotation.toVector4D() - saved[1].rotation.toVector4D()).length() < .0001,
              "Correction bake differs from preview");
    }
    check((src.sample(&baked, .5)[1].rotation.toVector4D() - q(65)).length() < .0001, "Wrong correction");
    check((src.sample(&base, .5)[1].rotation.toVector4D() - q(45)).length() < .0001, "Source mutated");
    qInfo() << "PASS sparse corrections, unequal skeletons, manual match and collision handling";
}
