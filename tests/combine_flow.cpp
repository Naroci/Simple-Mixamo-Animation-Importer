#include "window.h"
#include "view.h"
#include "combine_panel.h"
#include <QtTest>
#include <QtWidgets>
#include <cmath>
#include <map>

namespace {
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
void drag(QWidget &w, const QPolygon &path, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QTest::mousePress(&w, Qt::LeftButton, mods, path.first());
    for (const auto &p : path)
        QTest::mouseMove(&w, p);
    QTest::mouseRelease(&w, Qt::LeftButton, mods, path.last());
}
void testComposition() {
    Channel base{0, Property::Translation, "LINEAR", {3, 5}, {{0, 0, 0, 0}, {2, 0, 0, 0}}};
    Channel curve{1,
                  Property::Translation,
                  "CUBICSPLINE",
                  {1.5f, 2.5f},
                  {{0, 0, 0, 0}, {1, 0, 0, 0}, {3, 0, 0, 0}, {2, 0, 0, 0}, {5, 0, 0, 0}, {0, 0, 0, 0}}};
    Channel step{1, Property::Translation, "STEP", {2, 3}, {{8, 0, 0, 0}, {9, 0, 0, 0}}};
    std::vector<Clip> clips(3);
    clips[0].start = 3;
    clips[0].duration = 2;
    clips[0].channels = {base};
    clips[1].start = 1;
    clips[1].duration = 3;
    clips[1].channels = {curve};
    clips[2].start = 2;
    clips[2].duration = 1;
    clips[2].channels = {step};
    auto result = combineClips(clips, 0, {{1, {1}}});
    check(result.channels.size() == 2, "Combined channels missing");
    for (int k = 0; k <= 20; ++k) {
        float t = k * 0.1f;
        check((result.channels[1].sample(t) - curve.sample(1 + t * 1.5f)).length() < 0.0001f,
              "Cubic timing mismatch");
    }
    result = combineClips(clips, 0, {{1, {1}}, {2, {1}}});
    check(result.channels[1].sample(1).x() == 8 && result.channels[0].sample(1).x() == 1,
          "Layer priority or base motion mismatch");
}
void compareSavedPose(const Scene &from, const Clip &saved, int base,
                      const std::vector<MotionLayer> &layers) {
    QHash<int, int> ownership;
    for (const auto &layer : layers)
        for (int j : layer.joints)
            ownership[j] = layer.clip;
    std::map<std::pair<int, Property>, const Channel *> output;
    for (const auto &c : saved.channels)
        output[{c.node, c.path}] = &c;
    size_t expected = 0;
    for (int i = 0; i < int(from.clips.size()); ++i) {
        const auto &src = from.clips[i];
        for (const auto &ch : src.channels) {
            if (ownership.value(ch.node, base) != i)
                continue;
            ++expected;
            auto key = std::make_pair(ch.node, ch.path);
            check(output.count(key) == 1, "A source track was lost");
            for (float phase : {0.f, 0.17f, 0.51f, 0.93f, 1.f}) {
                auto a = ch.sample(src.start + phase * src.duration);
                auto b = output[key]->sample(saved.start + phase * saved.duration);
                check((a - b).length() < 0.0005f, "Exported pose disagrees with masked source animation");
            }
        }
    }
    check(expected == saved.channels.size(), "Unexpected channels in exported clip");
    check(std::abs(saved.duration - from.clips[base].duration) < 1e-5f, "Changed base duration");
}
void testVisibleMesh() {
    // The small triangle, controlled by joint 1, sits entirely behind the front triangle.
    auto s = std::make_shared<Scene>();
    s->nodes.resize(3);
    s->order = {0, 1, 2};
    s->skins.push_back({{0, 1, 2}, std::vector<QMatrix4x4>(3)});
    auto triangle = [&](float radius, float z, int joint) {
        Primitive p{};
        p.node = 0;
        p.skin = 0;
        p.image = -1;
        p.color = {1, 1, 1, 1};
        for (auto xy : {QPointF(-1, -1), QPointF(1, -1), QPointF(0, 1)}) {
            Vertex v{};
            v.position = {float(xy.x()) * radius, float(xy.y()) * radius, z};
            v.normal = {0, 0, 1};
            v.joints = {float(joint), 1, 0, 0};
            v.weights = {0.85f, 0.15f, 0, 0};
            p.vertices.push_back(v);
        }
        if (joint == 0)
            p.vertices[1].joints[0] = 2;
        p.indices = {0, 1, 2};
        s->parts.push_back(p);
    };
    triangle(1, 0.2f, 0);
    triangle(0.14f, 0, 1);
    s->evaluate(-1, 0);
    s->measure();
    View v;
    v.resize(560, 420);
    v.show();
    check(QTest::qWaitForWindowExposed(&v), "No GL window");
    v.setScene(s, true);
    v.editingMask = true;
    v.selectionTool = View::SelectionTool::Box;
    QSet<int> picked;
    v.picked = [&](auto result, auto, bool) { picked = result; };
    QTest::qWait(60);
    drag(v, {{3, 3}, {555, 415}});
    check(picked == QSet<int>{0, 2}, "Visible-surface picking selected an occluded or weakly weighted bone");
    v.selectionTool = View::SelectionTool::Lasso;
    drag(v, {{4, 4}, {550, 4}, {550, 410}, {4, 410}, {4, 4}});
    check(picked == QSet<int>{0, 2}, "Lasso and box disagree on the same surface");
}
} // namespace
int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QApplication::setStyle("Fusion");
    QTemporaryDir dir;
    QApplication::setOrganizationName("SimpleAnimImportTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    try {
        testComposition();
        testVisibleMesh();
        if (argc < 2)
            return 0;
        auto model = dir.filePath("model.glb");
        check(QFile::copy(argv[1], model), "Cannot copy model");
        QString error;
        QTimer modal;
        QObject::connect(&modal, &QTimer::timeout, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                error = box->text();
                box->reject();
            }
        });
        modal.start(25);
        Window w;
        w.resize(1320, 810);
        w.show();
        check(QTest::qWaitForWindowExposed(&w), "Viewer not exposed");
        w.openModel(model);
        check(error.isEmpty(), qPrintable(error));
        auto click = [&](QString name) {
            for (auto *b : w.findChildren<QPushButton *>())
                if (b->isVisible() && (b->accessibleName() == name || b->text() == name)) {
                    check(b->isEnabled(), qPrintable(name + " disabled"));
                    b->click();
                    QApplication::processEvents();
                    return;
                }
            throw std::runtime_error(("Missing control: " + name).toStdString());
        };
        auto *library = w.findChild<QListWidget *>("characterClips");
        int count = library->count();
        check(count >= 3, "The integration sample needs three skeletal clips");
        click("Combine clips");
        auto *viewer = static_cast<View *>(w.findChild<QOpenGLWidget *>());
        auto addLayer = [&](int index) {
            auto *rows = w.findChild<QListWidget *>("motionRows");
            int oldCount = rows->count();
            // Trigger the intended item directly so desktop focus changes during the
            // popup cannot send Return to the viewport or a different selection.
            QTimer::singleShot(0, &w, [&app, index] {
                auto *menu = qobject_cast<QMenu *>(app.activePopupWidget());
                if (!menu)
                    return;
                menu->actions().at(index)->trigger();
                menu->close();
            });
            click("Add motion");
            check(rows->count() == oldCount + 1 && rows->currentRow() == oldCount,
                  "Add Motion did not select the new layer");
        };
        auto reference = Scene::read(model);
        auto jointPoint = [&](const QString &suffix, float fraction) {
            for (auto edge : viewer->projectedBones()) {
                if (reference.nodes[edge.joint].name.endsWith(suffix, Qt::CaseInsensitive))
                    return edge.line.pointAt(fraction).toPoint();
            }
            throw std::runtime_error(("Missing test joint " + suffix).toStdString());
        };
        // Pick a clearly visible shaft. A hand has several outgoing segments, and its
        // projected finger or forearm bones can overlap after changing the motion.
        auto distinctPoint = [&](const QString &suffix) {
            const auto edges = viewer->projectedBones();
            QPoint best;
            double bestMargin = -1;
            for (const auto &edge : edges) {
                if (!reference.nodes[edge.joint].name.endsWith(suffix, Qt::CaseInsensitive))
                    continue;
                for (int step = 1; step < 10; ++step) {
                    QPoint candidate = edge.line.pointAt(step / 10.).toPoint();
                    if (!viewer->rect().contains(candidate))
                        continue;
                    double margin = 1000;
                    for (const auto &other : edges) {
                        if (other.joint == edge.joint)
                            continue;
                        QPointF axis = other.line.p2() - other.line.p1();
                        double lengthSquared = QPointF::dotProduct(axis, axis);
                        double along = QPointF::dotProduct(candidate - other.line.p1(), axis);
                        double t = lengthSquared ? std::clamp(along / lengthSquared, 0., 1.) : 0.;
                        margin = std::min(margin, QLineF(candidate, other.line.pointAt(t)).length());
                    }
                    if (margin > bestMargin) {
                        bestMargin = margin;
                        best = candidate;
                    }
                }
            }
            check(bestMargin >= 0, "Test bone outside viewport");
            return best;
        };
        auto point = [&](double x, double y) {
            return QPoint(qRound(x * viewer->width()), qRound(y * viewer->height()));
        };
        addLayer(1);
        // Start from a fixed point in the cycle so selection and camera framing are reproducible.
        for (auto *b : w.findChildren<QPushButton *>())
            if (b->accessibleName() == "Play or pause" && b->isChecked())
                b->click();
        click("Start of clip");
        click("Box selection");
        drag(*viewer, {point(.39, .33), point(.58, .61)});
        click("Quad View");
        QTest::qWait(150);
        auto panes = w.findChildren<QOpenGLWidget *>();
        check(panes.size() == 4, "Missing quad view");
        for (auto *pane : panes) {
            auto *v = static_cast<View *>(pane);
            check(v->isVisible() && v->isValid() && !v->projectedBones().empty(), "Invalid quad projection");
            drag(*v, {QPoint(2, 2), QPoint(v->width() - 2, v->height() - 2)});
            check(!viewer->selectedBones.isEmpty() && v->selectedBones == viewer->selectedBones,
                  "Quad selection failed");
        }
        click("Single");
        QTest::qWait(70);
        drag(*viewer, {point(.39, .33), point(.58, .61)});
        auto selected = viewer->selectedBones;
        check(!selected.isEmpty(), "No mesh joints selected");
        click("Select bones on the skeleton");
        check(viewer->selectedBones == selected, "Switching to bones lost the selection");
        click("Select on the visible mesh");
        check(viewer->selectedBones == selected, "Switching to mesh lost the selection");
        addLayer(2);
        check(viewer->selectedBones.isEmpty(), "Layers share the same mask");
        click("Freehand lasso selection");
        drag(*viewer, {point(.33, .12), point(.64, .14), point(.57, .43), point(.38, .40), point(.33, .12)});
        check(!viewer->selectedBones.isEmpty(), "Lasso failed on the model");
        addLayer(count >= 4 ? 3 : 1);
        click("Select bones on the skeleton");
        click("Box selection");
        drag(*viewer, {point(.34, .28), point(.58, .58)});
        check(!viewer->selectedBones.isEmpty(), "Bone box failed");
        click("Freehand lasso selection");
        drag(*viewer, {point(.32, .3), point(.59, .31), point(.55, .61), point(.32, .58), point(.32, .3)});
        check(!viewer->selectedBones.isEmpty(), "Bone lasso failed");
        click("Pick one bone");
        auto *motionList = w.findChild<QListWidget *>("motionRows");
        auto *panel = dynamic_cast<CombinePanel *>(motionList->parentWidget());
        check(panel, "Missing combination panel");
        // Replace the large test mask, then extend a hand selection by its descendants.
        click("Box selection");
        drag(*viewer, {QPoint(60, 120), QPoint(82, 140)});
        click("Pick one bone");
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::NoModifier, distinctPoint("RightForeArm"));
        check(viewer->selectedBones.size() == 1, "Single bone picking failed");
        auto *children = panel->findChild<QCheckBox *>();
        children->setChecked(true);
        auto palm = distinctPoint("RightHand");
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::ShiftModifier, palm);
        check(viewer->selectedBones.size() > 2, "Descendant selection failed");
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::ControlModifier, distinctPoint("RightHand"));
        check(viewer->selectedBones.size() == 1, "Subtracting a hand chain failed");
        children->setChecked(false);
        QTest::mouseClick(viewer, Qt::LeftButton, Qt::ShiftModifier, distinctPoint("RightHand"));
        auto third = viewer->selectedBones;
        addLayer(0);
        auto row = motionList->visualItemRect(motionList->currentItem());
        QTest::mouseClick(motionList->viewport(), Qt::LeftButton, Qt::NoModifier,
                          {row.right() - 10, row.top() + 15});
        check(motionList->count() == 3, "Removing a layer failed");
        check(motionList->model()->moveRow({}, 2, {}, 0), "Cannot reorder motion layers");
        motionList->setCurrentRow(0);
        check(viewer->selectedBones == third, "Reordering lost the joint mask");
        auto layers = panel->layers();
        click("Select on the visible mesh");
        click("Freehand lasso selection");
        auto *name = w.findChild<QLineEdit *>("combinedClipName");
        name->selectAll();
        QTest::keyClicks(name, "Walking gesture");
        if (argc > 2) {
            // Frame the selected hand from its visible side for the documentation capture.
            auto center = viewer->rect().center();
            QTest::mousePress(viewer, Qt::MiddleButton, Qt::NoModifier, center);
            QTest::mouseMove(viewer, center + QPoint(190, 0));
            QTest::mouseRelease(viewer, Qt::MiddleButton, Qt::NoModifier, center + QPoint(190, 0));
            for (int i = 0; i < 10; ++i)
                click("Next frame");
            motionList->scrollToItem(motionList->currentItem(), QAbstractItemView::PositionAtTop);
            QTest::qWait(50);
            const QPoint elbow = jointPoint("RightForeArm", 0), wrist = jointPoint("RightHand", 0);
            QLineF shaft(elbow, wrist);
            const QPointF axis = shaft.unitVector().p2() - shaft.p1();
            const QPointF side(-axis.y() * 13, axis.x() * 13);
            QPolygon outline;
            for (QPointF p : {QPointF(elbow) - axis * 7 + side, QPointF(wrist) + side,
                              QPointF(wrist) + axis * 15 + side * .7, QPointF(wrist) + axis * 20,
                              QPointF(wrist) + axis * 15 - side * .8, QPointF(elbow) - side,
                              QPointF(elbow) - axis * 10, QPointF(elbow) - axis * 7 + side})
                outline << p.toPoint();
            QTest::mousePress(viewer, Qt::LeftButton, Qt::NoModifier, outline.first());
            for (const auto &p : outline)
                QTest::mouseMove(viewer, p);
            check(w.grab().save(QString::fromLocal8Bit(argv[2]) + "/combine-viewer.png"),
                  "Screenshot failed");
            QTest::keyClick(viewer, Qt::Key_Escape);
            QTest::mouseRelease(viewer, Qt::LeftButton, Qt::NoModifier, outline.last());
        }
        click("Create Clip");
        check(library->count() == count + 1, "Create Clip failed");
        check(library->currentItem()->text() == "Walking gesture", "Wrong clip name");
        click("Save in original format");
        check(error.isEmpty(), qPrintable(error));
        auto saved = Scene::read(model);
        check(saved.clips.back().name == "Walking gesture" && saved.clips.back().duration > 0,
              "Saved clip missing");
        compareSavedPose(reference, saved.clips.back(), 0, layers);
        if (argc > 2) {
            auto copy = QString::fromLocal8Bit(argv[2]) + "/combined.glb";
            QSaveFile out(copy);
            QFile src(model);
            check(src.open(QIODevice::ReadOnly) && out.open(QIODevice::WriteOnly) &&
                      out.write(src.readAll()) == src.size() && out.commit(),
                  "Cannot keep verification model");
        }
        w.activateWindow();
        library->setFocus();
        QTest::qWait(100);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        check(library->count() == count, "Undo creation failed");
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        check(library->count() == count + 1, "Redo creation failed");
        click("Combine clips");
        addLayer(1);
        click("Cancel combination");
        check(library->count() == count + 1, "Cancel changed the library");
        w.openModel(model);
        check(library->count() == count + 1, "Clip missing on reopening");
        qInfo() << "PASS: weighted visible surface, mesh/bone box and lasso, independent motion masks, save, "
                   "undo, redo, cancel and reopen";
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
    return 0;
}
