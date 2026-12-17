#include "editor.h"
#include "transfer_dialog.h"
#include "window.h"
#include "view_grid.h"
#include <QtTest>

namespace {
void verify(bool ok, const char *message) {
    if (!ok)
        qFatal("%s", message);
}
void click(QWidget *w, const QString &name) {
    for (auto *b : w->findChildren<QPushButton *>())
        if (b->isVisible() && (b->text() == name || b->accessibleName() == name)) {
            verify(b->isEnabled(), qPrintable(name + " disabled"));
            b->click();
            QApplication::processEvents();
            return;
        }
    qFatal("No button %s", qPrintable(name));
}
void draw(QWidget *w, QPoint a, QPoint b) {
    QTest::mousePress(w, Qt::LeftButton, {}, a);
    QTest::mouseMove(w, b);
    QTest::mouseRelease(w, Qt::LeftButton, {}, b);
}
} // namespace
int main(int argc, char **argv) {
    QSurfaceFormat f;
    f.setVersion(3, 3);
    f.setProfile(QSurfaceFormat::CoreProfile);
    f.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(f);
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    QTemporaryDir tmp;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
    app.setOrganizationName("AnimationTest");
    QTimer watch;
    QObject::connect(&watch, &QTimer::timeout, [] {
        if (auto *m = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            qFatal("Unexpected prompt: %s", qPrintable(m->text()));
    });
    watch.start(50);
    QString root = QString::fromLocal8Bit(argv[1]);
    auto model = tmp.filePath("arms.glb");
    Window w;
    w.show();
    verify(QTest::qWaitForWindowExposed(&w), "No Qt window");
    w.openModel(root + "/first_person_armsglb/scene.gltf");
    auto *library = w.findChild<QListWidget *>("characterClips");
    QTimer::singleShot(200, [&] {
        auto *edit = dynamic_cast<Editor *>(app.activeModalWidget());
        verify(edit, "No editor");
        auto *tracks = dynamic_cast<Tracks *>(edit->findChild<QAbstractScrollArea *>("propertyTracks"));
        verify(tracks, "No timeline");
        auto *vp = tracks->viewport();
        int left = std::clamp(tracks->width() / 4, 218, 306);
        int width = vp->width() - left - 171;
        auto at = [&](float phase) { return left + 21 + qRound(width * phase); };
        QTest::mouseClick(vp, Qt::LeftButton, {}, QPoint(at(.4), 20));
        auto field = [&](QString name) {
            for (auto *f : edit->findChildren<QDoubleSpinBox *>())
                if (f->accessibleName() == name)
                    return f;
            qFatal("Missing field");
        };
        field("Rotation X")->setValue(14);
        click(edit, "Key Rotation");
        verify(std::abs(tracks->seconds - .4f) < .001, "Wrong time");
        draw(vp, {at(.4), 94}, {at(.5), 94});
        verify(std::abs(tracks->seconds - .5f) < .001, "Key drag failed");
        click(edit, "Undo");
        click(edit, "Redo");
        if (argc > 2)
            edit->grab().save(QString(argv[2]) + "/editor.png");
        click(edit, "Quad View");
        QTest::qWait(150);
        auto panes = edit->findChildren<QOpenGLWidget *>();
        verify(panes.size() == 4, "Missing panes");
        click(edit, "Auto Key   Off");
        for (auto *widget : panes) {
            auto *v = static_cast<View *>(widget);
            verify(v->isVisible() && v->isValid(), "Invalid editor pane");
            QPoint pivot;
            for (auto edge : v->projectedBones())
                if (edge.joint == tracks->current.node)
                    pivot = edge.line.p1().toPoint();
            verify(v->rect().contains(pivot), "Missing handle");
            for (auto tool : {"Move", "Rotate", "Scale"}) {
                click(edit, tool);
                QPoint start = pivot;
                if (QString(tool) == "Rotate")
                    start.rx() +=
                        qRound(std::clamp(std::min(v->width(), v->height()) * .17f, 34.f, 82.f)) + 10;
                draw(v, start, start + QPoint(3, -3));
            }
        }
        if (argc > 2)
            edit->grab().save(QString(argv[2]) + "/quad.png");
        click(edit, "Create Clip");
    });
    click(&w, "New animation");
    verify(library->count() == 1, "No created clip");
    QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
    verify(library->count() == 0, "Undo failed");
    QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    verify(library->count() == 1, "Redo failed");
    qInfo() << "PASS external glTF, key insertion, drag, quad handles, create and library history";

    QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
    QTimer::singleShot(180, [&] {
        auto *dialog = dynamic_cast<TransferDialog *>(app.activeModalWidget());
        verify(dialog, "Transfer dialog missing");
        dialog->openSource(root + "/usp/usp_test.glb");
        click(dialog, "P8 + reference");
        QTest::qWait(150);
        auto *mapping = dialog->findChild<QTableWidget *>("boneMapping");
        verify(mapping && mapping->rowCount() >= 45, "Missing source joints");
        auto *grip = static_cast<QComboBox *>(mapping->cellWidget(0, 2));
        verify(grip->currentText().contains("R_wrist_027"), "Wrong grip");
        auto *clip = dialog->findChild<QComboBox *>("sourceClips");
        verify(clip->currentText() == "Idle_Unsil", "Missing hold");
        if (argc > 2)
            dialog->grab().save(QString(argv[2]) + "/transfer.png");
        clip->setCurrentText("Shoot.1_Unsil");
        clip->activated(clip->currentIndex());
        dialog->findChild<QSlider *>()->setValue(1700);
        click(dialog, "Mirror X");
        click(dialog, "Mirror X");
        if (argc > 2)
            dialog->grab().save(QString(argv[2]) + "/shoot.png");
        QTimer::singleShot(120, [&] {
            auto *review = app.activeModalWidget();
            auto *confirm = review->findChild<QCheckBox *>();
            verify(confirm, "Missing hand review");
            confirm->click();
            click(review, "Create Clips");
        });
        click(dialog, "Review Clips…");
    });
    click(&w, "Transfer motion");
    verify(library->count() == 4, "Wrong number of clips");
    QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
    verify(library->count() == 0, "Parts undo failed");
    QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
    verify(library->count() == 4, "Parts redo failed");
    auto dest = tmp.filePath("motion.glb");
    QTimer::singleShot(150, [&] {
        auto *format = qobject_cast<QDialog *>(app.activeModalWidget());
        verify(format, "Export dialogue missing");
        format->accept();
        QTimer::singleShot(200, [&] {
            auto *save = qobject_cast<QFileDialog *>(app.activeModalWidget());
            verify(save, "File dialog missing");
            save->setDirectory(tmp.path());
            save->selectFile(dest);
            save->findChild<QLineEdit *>("fileNameEdit")->setText(dest);
            static_cast<QDialog *>(save)->accept();
        });
    });
    click(&w, "Export character");
    verify(QFile::exists(dest), "GLB export missing");
    if (argc > 2)
        QFile::copy(dest, QString(argv[2]) + "/motion.glb");
    auto out = Scene::read(dest);
    auto ref = Scene::read(root + "/tests/Arns_PreEdited_1.glb");
    verify(out.parts.size() >= 9 && out.clips.size() == 4, "Missing animation or geometry");
    out.evaluate(0, 0);
    ref.evaluate(0, 0);
    auto find = [](Scene &s, QString name) {
        for (int i : s.order)
            if (s.nodes[i].name == name)
                return i;
        qFatal("Unknown bone");
    };
    for (int i : jointsOf(out)) {
        int j = find(ref, out.nodes[i].name);
        verify((origin(out.nodes[i].world) - origin(ref.nodes[j].world)).length() < .001,
               "Incorrect calibration");
    }
    auto travel = [&](QString name, int index) {
        int part = find(out, name), body = find(out, "Body");
        float most = 0;
        QVector3D start;
        for (int k = 0; k <= 100; k++) {
            out.evaluate(index, k * .01f * out.clips[index].duration);
            auto delta = origin(out.nodes[body].world.inverted() * out.nodes[part].world);
            if (!k)
                start = delta;
            most = std::max(most, (delta - start).length());
        }
        qInfo() << name << "travel" << most;
        return most;
    };
    verify(travel("Magazine", 3) > 1 && travel("Schlitten", 1) > .01 && travel("Barrel", 1) < .001,
           "Independent rigid motion");
    auto src = Scene::read(root + "/usp/usp_test.glb");
    Transfer transfer(src, out);
    auto data = transfer.save();
    verify(transfer.restore(data), "Mapping round trip");
    data["signature"] = "wrong";
    verify(!transfer.restore(data), "Unsafe profile reuse");
    qInfo() << "PASS synchronized USP transfer, verified reference, four clips, parts, undo, export";
}
