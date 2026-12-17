#include "editor.h"
#include "in_place_page.h"
#include "transfer_dialog.h"
#include "window.h"
#include <QtTest>

namespace {
void check(bool ok, const char *message) {
    if (!ok)
        qFatal("%s", message);
}
QPushButton *button(QWidget *parent, QString name) {
    for (auto *b : parent->findChildren<QPushButton *>())
        if (b->isVisible() && (b->text() == name || b->accessibleName() == name))
            return b;
    qFatal("No button %s", qPrintable(name));
}
void selectFile(QString file) {
    QTimer::singleShot(120, [file] {
        auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        check(dialog, "Expected file picker");
        if (file.isEmpty()) {
            dialog->reject();
            return;
        }
        dialog->selectFile(file);
        dialog->findChild<QLineEdit *>("fileNameEdit")->setText(file);
        static_cast<QDialog *>(dialog)->accept();
    });
}
} // namespace

int main(int argc, char **argv) {
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    app.setOrganizationName("WorkspaceTest");
    const auto model = QFileInfo(argv[1]).absoluteFilePath();
    const auto clip = QFileInfo(argv[2]).absoluteFilePath();
    QTimer watch;
    QObject::connect(&watch, &QTimer::timeout, [] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (auto *message = qobject_cast<QMessageBox *>(dialog))
            qFatal("Unexpected dialog: %s", qPrintable(message->text()));
        if (dialog && dialog->windowTitle() == "Add Animations" && dialog->findChild<QTableWidget *>())
            dialog->accept();
    });
    watch.start(30);
    for (QString mode : {"Animation Editor", "Transfer Motion", "In Place"}) {
        Window w;
        w.resize(1280, 800);
        w.show();
        check(QTest::qWaitForWindowExposed(&w), "Window not exposed");
        auto *workspace = w.findChild<QToolButton *>("workspaceButton");
        auto *stack = w.findChild<QStackedWidget *>("workspaces");
        auto *recent = w.findChild<QToolButton *>("recentModels");
        auto *open = button(&w, "Open model");
        auto *add = button(&w, "Add animations");
        auto page = [&] { return dynamic_cast<WorkspacePage *>(stack->currentWidget()); };
        auto switchTo = [&](QString label) {
            workspace->click();
            auto *menu = app.activePopupWidget();
            check(menu, "Workspace menu unavailable");
            button(menu, label)->click();
            QTest::qWait(120);
            check(workspace->text() == label && !app.activePopupWidget(), "Workspace did not switch");
        };
        if (mode == "Animation Editor") {
            switchTo("Transfer Motion");
            switchTo("In Place");
            switchTo("Clips");
            check(!page() && open->isEnabled(), "Cannot return to the empty clip library");
        }
        switchTo(mode);
        check(page() && page()->waitingForInput(), "Expected empty workspace");
        check(open->isEnabled() && recent->isEnabled() && !add->isEnabled(), "Incorrect file controls");
        check(!button(page(), mode == "Transfer Motion" ? "Source…" : "Create Clip")->isEnabled(),
              "Editing enabled without a model");
        if (argc > 3)
            w.grab().save(QString(argv[3]) + "/" + mode + ".png");
        if (mode == "Animation Editor") {
            auto *editor = dynamic_cast<Editor *>(page());
            check(editor && !button(editor, "Move")->isEnabled(), "Empty editor tools");
            QTest::keyClick(editor, Qt::Key_I);
            QTest::keyClick(editor, Qt::Key_Space);
            check(!editor->canUndo(), "Empty editor modified a draft");
            button(&w, "Quad View")->click();
            QTest::qWait(140);
            check(editor->views()->panes().size() == 4, "Empty quad layout");
            for (auto *pane : editor->views()->panes())
                check(pane->isValid() && pane->isVisible(), "Missing empty quad pane");
            selectFile({});
            open->click();
            check(page() == editor, "Cancelled picker closed empty editor");
            selectFile(model);
            open->click();
            auto *loaded = dynamic_cast<Editor *>(page());
            check(loaded && loaded->views()->isQuad() && button(loaded, "Move")->isEnabled(),
                  "Editor did not activate in quad view");
        } else if (mode == "Transfer Motion") {
            check(!page()->acceptDrops(), "Empty transfer would capture the model as a source");
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(model)});
            QDragEnterEvent enter({100, 100}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &enter);
            check(enter.isAccepted(), "Model drag rejected");
            QDropEvent drop({100, 100}, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &drop);
            auto *transfer = dynamic_cast<TransferDialog *>(page());
            check(drop.isAccepted() && transfer && transfer->acceptDrops() && !transfer->hasSource() &&
                      button(transfer, "Source…")->isEnabled(), "Dropped model was not set as target");
        } else {
            auto *menu = recent->menu();
            menu->popup(recent->mapToGlobal(recent->rect().bottomLeft()));
            QTest::qWait(70);
            auto *entry = menu->actions().last();
            check(entry->data().toString() == model, "Missing recent model");
            menu->hide();
            entry->trigger();
            check(dynamic_cast<InPlacePage *>(page()) && !page()->waitingForInput(),
                  "Recent model did not activate In Place");
            switchTo("Clips");
            auto *list = w.findChild<QListWidget *>("characterClips");
            list->selectAll();
            button(&w, "Delete selected clips")->click();
            check(!list->count(), "Expected a model without clips");
            switchTo(mode);
            check(page()->waitingForInput() && add->isEnabled(), "Cannot add the first clip in place");
            selectFile(clip);
            add->click();
            check(list->count() && button(page(), "Create Clip")->isEnabled(), "First clip unavailable");
        }
        check(workspace->text() == mode && page() && !page()->waitingForInput() && !open->isEnabled(),
              "Workspace not activated after loading");
    }
    qInfo() << "PASS empty workspaces, picker, drag and drop, recent models and first clip";
}
