#include "editor.h"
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
}
