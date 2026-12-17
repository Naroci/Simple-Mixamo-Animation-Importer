#include "window.h"
#include "view.h"
#include "in_place_page.h"
#include "pose.h"
#include <QtTest>
#include <QtWidgets>
#include <QSurfaceFormat>
#include <stdexcept>

namespace {
void check(bool success, const char *msg) {
    if (!success)
        throw std::runtime_error(msg);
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
    if (argc < 3)
        return 2;
    QTemporaryDir dir;
    QString model = dir.filePath(QFileInfo(argv[1]).fileName());
    try {
        check(QFile::copy(argv[1], model), "Could not copy sample");
        Window w;
        w.show();
        check(QTest::qWaitForWindowExposed(&w), "Window not exposed");
        bool acceptedImport = false;
        QString unexpected;
        QTimer modal;
        QObject::connect(&modal, &QTimer::timeout, &w, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog || qobject_cast<QProgressDialog *>(dialog))
                return;
            if (dialog->windowTitle() == "Add Animations") {
                auto *table = dialog->findChild<QTableWidget *>();
                if (table && table->rowCount()) {
                    table->item(0, 0)->setText("Viewer Walk");
                    acceptedImport = true;
                    dialog->accept();
                }
            } else if (dialog->windowTitle() == "Export Character") {
                if (auto *file = qobject_cast<QFileDialog *>(dialog)) {
                    file->selectFile(dir.filePath("selected.glb"));
                    QMetaObject::invokeMethod(file, "accept");
                } else {
                    for (auto *combo : dialog->findChildren<QComboBox *>())
                        if (combo->itemText(0).startsWith("All clips"))
                            combo->setCurrentIndex(1);
                    dialog->accept();
                }
            } else if (auto *input = qobject_cast<QInputDialog *>(dialog)) {
                input->setTextValue("Walk");
                input->accept();
            } else if (auto *error = qobject_cast<QMessageBox *>(dialog)) {
                unexpected = error->text();
                dialog->reject();
            }
        });
        modal.start(15);
        w.openModel(model);
        check(unexpected.isEmpty(), qPrintable(unexpected));
        auto *list = w.findChild<QListWidget *>("characterClips");
        int count = list->count();
        check(count > 0, "Model clips missing");
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(argv[2])});
        QDragEnterEvent enter({100, 100}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &enter);
        QDropEvent drop({100, 100}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &drop);
        check(unexpected.isEmpty(), qPrintable(unexpected));
        check(acceptedImport && list->count() == count + 1, "Clip import failed");
        auto click = [&](QString tip) {
            for (auto *b : w.findChildren<QPushButton *>())
                if (b->accessibleName() == tip) {
                    b->click();
                    return;
                }
            throw std::runtime_error("Control not found");
        };
        auto *bar = w.findChild<QWidget *>("fileBar");
        auto *label = w.findChild<QLabel *>("currentModel");
        check(bar && bar->width() == w.width() && bar->height() == 63, "Toolbar is not full width");
        check(label && label->text().endsWith("*"), "Missing filename or dirty marker");
        click("Undo");
        check(list->count() == count, "Toolbar undo failed");
        click("Redo");
        check(list->count() == count + 1, "Toolbar redo failed");
        click("Rename clip");
        check(list->currentItem()->text() == "Walk", "Rename failed");
        auto *view = w.findChild<QOpenGLWidget *>();
        check(view && view->isValid(), "OpenGL viewport unavailable");
        click("Start of clip");
        QTest::qWait(40);
        auto first = view->grabFramebuffer();
        click("End of clip");
        click("Previous frame");
        QTest::qWait(40);
        auto second = view->grabFramebuffer();
        check(!first.isNull() && first != second, "Animation preview did not change");
        click("Start of clip");
        click("Play or pause");
        QTest::qWait(410);
        click("Play or pause");
        if (argc > 3)
            check(w.grab().save(argv[3]), "Could not save screenshot");
        auto *workspace = bar->findChild<QToolButton *>("workspaceButton");
        check(workspace && workspace->text() == "Clips", "Incorrect workspace label");
        check(w.centralWidget()->y() == bar->height(), "Extra toolbar row");
        QTest::mouseClick(workspace, Qt::LeftButton);
        QTest::qWait(70);
        auto *menu = app.activePopupWidget();
        check(menu && menu->findChildren<QPushButton *>().size() == 4, "Expected four workspace tiles");
        if (argc > 3) {
            auto capture = w.grab();
            menu->render(&capture, w.mapFromGlobal(menu->mapToGlobal(QPoint())));
            capture.save(QString(argv[3]) + "-menu.png");
        }
        QTest::keyClick(menu->focusWidget(), Qt::Key_Escape);
        check(!app.activePopupWidget() && workspace->text() == "Clips", "Esc changed workspace");
        w.resize(850, 720);
        QTest::qWait(100);
        check(w.width() == 850 && bar->width() == 850, "Cannot shrink toolbar");
        for (auto *b : bar->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly)) {
            check(bar->rect().contains(b->geometry()), "Clipped action");
            check(!b->icon().isNull() && !b->toolTip().isEmpty(), "Missing toolbar icon or tooltip");
            if (b->accessibleName() == "Open model")
                check(b->text().isEmpty() && b->shortcut() == QKeySequence::Open,
                      "Compact mode lost the shortcut");
        }
        if (argc > 3)
            w.grab().save(QString(argv[3]) + "-compact.png");
        w.resize(1250, 810);
        click("Quad View");
        QTest::qWait(140);
        if (argc > 3)
            w.grab().save(QString(argv[3]) + "-quad.png");
        QMap<QString, QMatrix4x4> cameras;
        for (auto *gl : w.findChildren<QOpenGLWidget *>()) {
            auto *pane = static_cast<View *>(gl);
            cameras[pane->paneName] = pane->cameraMatrix();
        }
        check(cameras.size() == 4 && cameras["Front"] != cameras["Right"] &&
                  cameras["Top"] != cameras["Front"],
              "World axis cameras followed the model facing");
        click("Single");
        click("Export character");
        check(unexpected.isEmpty(), qPrintable(unexpected));
        auto subset = Scene::read(dir.filePath("selected.glb"));
        check(subset.clips.size() == 1 && subset.clips[0].name == "Walk", "Selected clip export failed");
        QTest::keyClick(workspace, Qt::Key_Down);
        check(app.activePopupWidget() == menu, "Could not reopen the workspace menu");
        QTest::keyClick(menu->focusWidget(), Qt::Key_Right);
        QTest::keyClick(menu->focusWidget(), Qt::Key_Down);
        QTest::keyClick(menu->focusWidget(), Qt::Key_Return);
        check(workspace->text() == "In Place", "Keyboard navigation failed");
        QTest::qWait(180);
        auto *stack = w.findChild<QStackedWidget *>("workspaces");
        auto *fix = dynamic_cast<InPlacePage *>(stack->currentWidget());
        check(fix && fix->window() == &w && !app.activeModalWidget(), "Expected embedded In Place");
        if (argc > 3)
            w.grab().save(QString(argv[3]) + "-place.png");
        for (auto *b : fix->findChildren<QPushButton *>())
            if (b->text() == "Create Clip")
                b->click();
        check(workspace->text() == "Clips", "Did not return to Clips");
        check(list->count() == count + 2 && list->currentItem()->text() == "Walk In Place",
              "In-place copy missing");
        check(QFile::remove(dir.filePath("selected.glb")), "Cannot refresh the test export");
        click("Export character");
        auto fixed = Scene::read(dir.filePath("selected.glb"));
        check(fixed.clips.size() == 1 && fixed.hips >= 0, "Missing in-place target");
        fixed.evaluate(0, 0);
        auto start = origin(fixed.nodes[fixed.hips].world);
        for (int k = 0; k <= 90; k++) {
            float t = fixed.clips[0].duration * k / 90.f;
            fixed.evaluate(0, t);
            subset.evaluate(0, t);
            auto pos = origin(fixed.nodes[fixed.hips].world);
            auto original = origin(subset.nodes[subset.hips].world);
            check(std::abs(pos.x() - start.x()) < .001 && std::abs(pos.z() - start.z()) < .001 &&
                      std::abs(pos.y() - original.y()) < .001,
                  "Exported hip drift or height change");
        }
        click("Undo");
        check(list->count() == count + 1, "Undo in place");
        click("Save in original format");
        check(unexpected.isEmpty(), qPrintable(unexpected));
        w.openModel(model);
        check(list->count() == count + 1, "Saved clip missing");
        auto matches = list->findItems("Walk", Qt::MatchExactly);
        check(!matches.isEmpty(), "Clip name did not survive saving");
        list->setCurrentItem(matches.front());
        click("Delete selected clips");
        check(list->count() == count, "Delete failed");
        w.activateWindow();
        list->setFocus();
        QTest::qWait(150);
        QTest::keyClick(&w, Qt::Key_Z, Qt::ControlModifier);
        check(list->count() == count + 1, "Undo failed");
        click("Delete selected clips");
        click("Save in original format");
        w.openModel(model);
        check(unexpected.isEmpty(), qPrintable(unexpected));
        check(list->count() == count, "Deleted clip returned");
        qInfo() << "PASS: viewer import, animated preview, rename, undo, save, delete and reopen";
    } catch (const std::exception &e) {
        qCritical() << e.what();
        return 1;
    }
    return 0;
}
