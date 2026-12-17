#include "window.h"
#include "editor.h"
#include "in_place_page.h"
#include "transfer_dialog.h"
#include "icons.h"
#include "files.h"
#include "combine_panel.h"
#include "view.h"
#include "view_grid.h"
#include "timeline.h"
#include <QtWidgets>
#include <QJsonDocument>
#include <QJsonArray>
#include <QProcess>
#include <cmath>
#include <functional>

namespace {
// A single edge-to-edge action strip, following the SimpleCut window layout.
class FileBar final : public QWidget {
  public:
    FileBar() {
        setObjectName("fileBar");
        setFixedHeight(63);
        row = new QHBoxLayout(this);
        row->setContentsMargins(10, 0, 14, 1);
        row->setSpacing(0);
        row->setSizeConstraint(QLayout::SetNoConstraint);
        setAttribute(Qt::WA_StyledBackground);
    }
    void separator() {
        auto *rule = new QWidget;
        rule->setObjectName("separator");
        rule->setFixedSize(1, 28);
        row->addSpacing(5);
        row->addWidget(rule);
        row->addSpacing(5);
    }
    void prepare(QLabel *label) {
        file = label;
        for (auto *b : findChildren<QPushButton *>(QString(), Qt::FindDirectChildrenOnly)) {
            b->setIconSize({22, 22});
            b->setFixedHeight(62);
            if (b->text().isEmpty())
                b->setFixedWidth(48);
            else
                labels.insert(b, b->text());
        }
        adapt();
    }
    QHBoxLayout *row;

  protected:
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        adapt();
    }

  private:
    QLabel *file = nullptr;
    QMap<QPushButton *, QString> labels;
    void adapt() {
        if (!file)
            return;
        // Reserve room for the current filename before hiding action labels.
        int wide = 430;
        for (auto [button, label] : labels.asKeyValueRange())
            wide += button->fontMetrics().horizontalAdvance(label) + 50;
        for (auto [button, label] : labels.asKeyValueRange()) {
            const bool hide = width() < wide && (!button->isCheckable() || width() < 850);
            auto text = hide ? QString() : "  " + label;
            if (button->text() != text) {
                const auto key = button->shortcut();
                button->setText(text);
                button->setShortcut(key);
            }
            button->setFixedWidth(hide ? 48 : button->fontMetrics().horizontalAdvance(label) + 55);
        }
    }
};
class FileLabel final : public QLabel {
  public:
    FileLabel() {
        setObjectName("currentModel");
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setTextFormat(Qt::PlainText);
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setPen(QColor("#c5cbd4"));
        auto area = rect().adjusted(12, 0, -12, 0);
        p.drawText(area, Qt::AlignLeft | Qt::AlignVCenter,
                   fontMetrics().elidedText(text(), Qt::ElideMiddle, area.width()));
    }
};
class Change : public QUndoCommand {
  public:
    Change(QString label, std::function<void()> apply, std::function<void()> restore)
        : QUndoCommand(label), apply(std::move(apply)), restore(std::move(restore)) {}
    void redo() override { apply(); }
    void undo() override { restore(); }

  private:
    std::function<void()> apply, restore;
};
QPushButton *button(QString text, QString tip, QLayout *layout, std::function<void()> fn) {
    auto *b = new QPushButton(text);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    layout->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, std::move(fn));
    return b;
}
QString uniqueName(QString name, const QSet<QString> &used) {
    if (!used.contains(name.toCaseFolded()))
        return name;
    for (int i = 2;; ++i) {
        auto version = QString("%1 (%2)").arg(name).arg(i);
        if (!used.contains(version.toCaseFolded()))
            return version;
    }
}
void message(QWidget *parent, const std::exception &e) {
    QMessageBox::warning(parent, "SimpleAnimImport", QString::fromUtf8(e.what()));
}
} // namespace

Window::Window() {
    auto dark = palette();
    dark.setColor(QPalette::WindowText, QColor("#e5e9f1"));
    dark.setColor(QPalette::ButtonText, QColor("#e5e9f1"));
    dark.setColor(QPalette::Text, QColor("#e5e9f1"));
    dark.setColor(QPalette::Base, QColor("#20232a"));
    dark.setColor(QPalette::Button, QColor("#2a2e36"));
    dark.setColor(QPalette::Window, QColor("#1b1e24"));
    setPalette(dark);
    setAcceptDrops(true);
    resize(1240, 750);
    setMinimumSize(850, 525);
    setStyleSheet(R"(
    QWidget {background:#1b1e24;color:#e5e9f1;font:10pt "Inter","Segoe UI",sans-serif;}
    QPushButton,QToolButton,QComboBox,QDoubleSpinBox,QLineEdit {background:#2a2e36;border:1px solid #484e59;border-radius:5px;padding:6px 10px;}
    QPushButton:hover,QToolButton:hover {background:#353b46;}
    QPushButton:checked,QToolButton:checked {background:#245991;border-color:#488cdb;}
    QPushButton:disabled {color:#767e8b;}
    QListWidget,QListView,QTableWidget {background:#20232a;border:0;outline:0;selection-background-color:#236ac4;}
    QListWidget::item {padding:9px 8px;border-bottom:1px solid #333740;}
    QListWidget::item:selected {background:#236ac4;color:white;}
    QFrame#panel {border:1px solid #424751;border-radius:7px;background:#20232a;}
    QSplitter::handle {background:#16191d;width:5px;}
    QHeaderView::section {background:#272c34;color:#d9e1ed;padding:5px;}
    QWidget#fileBar {background:#2a2b2d;border-bottom:1px solid #64666a;}
    QWidget#fileBar > QWidget#separator {background:#62656a;}
    QWidget#fileBar > QLabel {background:transparent;font-size:15px;}
    QWidget#fileBar > QAbstractButton {
        background:transparent;border:0;border-bottom:3px solid transparent;border-radius:0;
        padding:3px 0 0 0;font-size:15px;
    }
    QWidget#fileBar > QAbstractButton:enabled:hover {background:#3b3e44;}
    QWidget#fileBar > QAbstractButton:focus {border-bottom-color:#74889b;}
    QWidget#fileBar > QAbstractButton:checked {background:#233f59;border-bottom-color:#55adff;}
    QWidget#fileBar > QAbstractButton:pressed {background:#2b506e;}
    QWidget#fileBar > QToolButton::menu-indicator {image:none;width:0;}
    QToolTip {background:#262b32;color:white;border:1px solid #67707d;}
    )");
    auto *shell = new QWidget;
    setCentralWidget(shell);
    auto *body = new QVBoxLayout(shell);
    body->setSpacing(0);
    body->setContentsMargins(0, 0, 0, 0);
    auto *tabs = new QWidget;
    tabs->setObjectName("modes");
    tabs->setStyleSheet("QWidget#modes {background:#202329;border-bottom:1px solid #41454d;}"
                        "QWidget#modes "
                        "QPushButton{font-size:14px;background:transparent;border:none;border-radius:0;"
                        "padding:0 16px;height:42px;}"
                        "QWidget#modes QPushButton:hover:enabled{background:#343942;}"
                        "QWidget#modes QPushButton:checked{background:#223d55;border-bottom:2px solid "
                        "#55adff;color:#b6dfff;}");
    auto *nav = new QHBoxLayout(tabs);
    nav->setContentsMargins(12, 0, 15, 0);
    nav->setSpacing(0);
    modes = new QButtonGroup(this);
    int index = 0;
    for (auto [icon, label] : {std::pair{Icon::Clip, "Clips"},
                               {Icon::Rename, "Animation Editor"},
                               {Icon::Transfer, "Transfer Motion"},
                               {Icon::Frame, "In Place"}}) {
        auto *b = new QPushButton(lineIcon(icon), "  " + QString(label));
        b->setIconSize({18, 18});
        b->setCheckable(true);
        b->setToolTip(label);
        b->setAccessibleName(label);
        b->setFocusPolicy(Qt::NoFocus);
        nav->addWidget(b);
        modes->addButton(b, index++);
    }
    modes->button(0)->setChecked(true);
    connect(modes, &QButtonGroup::idClicked, this, &Window::switchPage);
    nav->addStretch();
    body->addWidget(tabs);
    workspaces = new QStackedWidget;
    workspaces->setObjectName("workspaces");
    body->addWidget(workspaces, 1);
    auto *center = new QWidget;
    workspaces->addWidget(center);
    auto *outer = new QVBoxLayout(center);
    outer->setContentsMargins(8, 7, 8, 6);
    outer->setSpacing(7);
    auto *strip = new FileBar;
    setMenuWidget(strip);
    auto *bar = strip->row;
    auto *recent = new QToolButton;
    recent->setObjectName("recentModels");
    recent->setIcon(lineIcon(Icon::Clock));
    recent->setIconSize({22, 22});
    recent->setFixedWidth(43);
    recent->setToolTip("Recent Models");
    recent->setAccessibleName("Recent Models");
    recent->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(recent);
    menu->setObjectName("recentMenu");
    menu->setToolTipsVisible(true);
    recent->setMenu(menu);
    bar->addWidget(recent);
    recent->setFixedHeight(62);
    strip->separator();
    recentButton = recent;
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        menu->addSection("Recent Models");
        const auto paths = QSettings().value("files/recent").toStringList();
        if (paths.isEmpty())
            menu->addAction("No recent models")->setEnabled(false);
        QHash<QString, int> names;
        for (const auto &path : paths)
            ++names[QFileInfo(path).fileName()];
        for (const auto &path : paths) {
            const QFileInfo file(path);
            QString text =
                names.value(file.fileName()) > 1 ? QDir::toNativeSeparators(path) : file.fileName();
            auto *entry = menu->addAction(text.replace("&", "&&"));
            entry->setData(path);
            entry->setToolTip(QDir::toNativeSeparators(path));
            entry->setEnabled(!busy && !composing && file.isFile());
        }
    });
    connect(menu, &QMenu::triggered, this, [this](QAction *entry) {
        if (entry->data().isValid())
            openModel(entry->data().toString());
    });
    auto *open = button("Open Model", "Open model", bar, [this] {
        auto p = chooseFiles(this, "Open Model", QFileInfo(source).absolutePath()).value(0);
        if (!p.isEmpty())
            openModel(p);
    });
    openButton = open;
    open->setIcon(lineIcon(Icon::Open));
    open->setShortcut(QKeySequence::Open);
    addButton = button("Add Animations", "Add animations", bar, [this] { chooseAdd(); });
    strip->separator();
    saveButton = button("Save", "Save in original format", bar, [this] { save(false); });
    saveButton->setIcon(lineIcon(Icon::Save));
    saveButton->setShortcut(QKeySequence::Save);
    exportButton = button("Export", "Export character", bar, [this] { save(true); });
    addButton->setIcon(lineIcon(Icon::Add));
    exportButton->setIcon(lineIcon(Icon::Export));
    strip->separator();
    undoButton = button("", "Undo", bar, [this] {
        if (auto *editor = dynamic_cast<Editor *>(page))
            editor->step(false);
        else if (!page && !composing && !busy)
            history.undo();
    });
    redoButton = button("", "Redo", bar, [this] {
        if (auto *editor = dynamic_cast<Editor *>(page))
            editor->step(true);
        else if (!page && !composing && !busy)
            history.redo();
    });
    undoButton->setIcon(lineIcon(Icon::Undo));
    redoButton->setIcon(lineIcon(Icon::Redo));
    connect(&history, &QUndoStack::indexChanged, this, [this] { updateButtons(); });
    strip->separator();
    fileLabel = new FileLabel;
    bar->addWidget(fileLabel, 1);
    strip->separator();
    auto *split = new QSplitter;
    outer->addWidget(split, 1);
    auto *viewer = viewerGrid = new ViewGrid;
    viewer->addControls(bar);
    strip->prepare(fileLabel);
    view = viewer->main;
    split->addWidget(viewer);
    auto *tools = new QWidget(view);
    tools->setStyleSheet("background:transparent;");
    auto *row = new QHBoxLayout(tools);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(3);
    auto *orbit = button("", "Orbit", row, [this] {
        view->panTool = false;
        view->refreshMask();
    });
    auto *pan = button("", "Pan", row, [this] {
        view->panTool = true;
        view->refreshMask();
    });
    auto *modes = new QButtonGroup(this);
    for (auto *b : {orbit, pan}) {
        b->setCheckable(true);
        modes->addButton(b);
    }
    orbit->setChecked(true);
    auto *skeleton = button("", "Show skeleton", row, [this] {
        view->bones = !view->bones;
        view->refreshMask();
    });
    skeleton->setCheckable(true);
    auto *frame = button("", "Frame model", row, [viewer] { viewer->frameAll(); });
    frame->setShortcut(QKeySequence("F"));
    for (auto [b, icon] : {std::pair(orbit, Icon::Orbit), std::pair(pan, Icon::Pan),
                           std::pair(skeleton, Icon::Skeleton), std::pair(frame, Icon::Frame)}) {
        b->setIcon(lineIcon(icon));
        b->setIconSize({18, 18});
        b->setFixedSize(34, 32);
    }
    navigationTools = tools;
    tools->move(10, 10);
    tools->adjustSize();
    maskTools = new QWidget(view);
    auto *selectionBar = new QHBoxLayout(maskTools);
    selectionBar->setContentsMargins(0, 0, 0, 0);
    selectionBar->setSpacing(3);
    auto addToggle = [&](QButtonGroup *group, QString label, QString tip, auto fn) {
        auto *b = button(label, tip, selectionBar, fn);
        b->setCheckable(true);
        group->addButton(b);
        return b;
    };
    auto *toolsGroup = new QButtonGroup(maskTools);
    auto *point = addToggle(toolsGroup, "", "Pick one bone", [this] {
        view->selectionTool = View::SelectionTool::Point;
        updateMask();
    });
    point->setIcon(lineIcon(Icon::Orbit));
    auto *displayGroup = new QButtonGroup(maskTools);
    auto setDisplay = [this](bool mesh) {
        view->meshMask = mesh;
        QSettings().setValue("combine/meshMask", mesh);
        updateMask();
    };
    auto *mesh =
        addToggle(displayGroup, "Mesh", "Select on the visible mesh", [setDisplay] { setDisplay(true); });
    auto *bones =
        addToggle(displayGroup, "Bones", "Select bones on the skeleton", [setDisplay] { setDisplay(false); });
    mesh->setIcon(lineIcon(Icon::Mesh));
    bones->setIcon(lineIcon(Icon::Skeleton));
    view->meshMask = QSettings().value("combine/meshMask", true).toBool();
    (view->meshMask ? mesh : bones)->setChecked(true);
    selectionBar->addSpacing(7);
    auto *box = addToggle(toolsGroup, "Box", "Box selection", [this] {
        view->selectionTool = View::SelectionTool::Box;
        updateMask();
    });
    auto *lasso = addToggle(toolsGroup, "Lasso", "Freehand lasso selection", [this] {
        view->selectionTool = View::SelectionTool::Lasso;
        updateMask();
    });
    box->setIcon(lineIcon(Icon::Box));
    lasso->setIcon(lineIcon(Icon::Lasso));
    view->selectionTool = View::SelectionTool::Lasso;
    lasso->setChecked(true);
    maskTools->adjustSize();
    maskTools->move(10, 10);
    viewer->layoutChanged = [this, mesh, bones, box, lasso](bool quad) {
        if (activeGrid)
            activeGrid->setQuad(quad);
        navigationTools->move(10, quad ? 31 : 10);
        maskTools->move(10, quad ? 31 : 10);
        for (auto *b : {mesh, bones, box, lasso}) {
            if (quad)
                b->setProperty("fullLabel", b->text());
            b->setText(quad ? QString() : b->property("fullLabel").toString());
        }
        maskTools->adjustSize();
    };
    maskTools->hide();
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    auto *side = new QVBoxLayout(panel);
    auto *title = new QLabel("Clips");
    title->setStyleSheet("font-size:15pt;font-weight:bold;background:transparent;");
    side->addWidget(title);
    search = new QLineEdit;
    search->setPlaceholderText("Search clips…");
    search->setClearButtonEnabled(true);
    side->addWidget(search);
    list = new QListWidget;
    list->setObjectName("characterClips");
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    side->addWidget(list, 1);
    auto *actions = new QHBoxLayout;
    side->addLayout(actions);
    renameButton = button("Rename…", "Rename clip", actions, [this] {
        if (current < 0)
            return;
        auto next = entries;
        auto pos = std::find_if(next.begin(), next.end(), [this](auto &e) { return e.index == current; });
        if (pos == next.end())
            return;
        bool ok;
        auto name = QInputDialog::getText(this, "Rename Clip", "Clip name", QLineEdit::Normal, pos->name, &ok)
                        .trimmed();
        if (!ok || name.isEmpty() || name == pos->name)
            return;
        for (auto &e : next)
            if (e.index != current && !e.name.compare(name, Qt::CaseInsensitive)) {
                QMessageBox::information(this, "Rename Clip", "A clip already uses this name.");
                return;
            }
        pos->name = name;
        edit(std::move(next), current, "Rename clip");
    });
    renameButton->setMinimumHeight(36);
    renameButton->setShortcut(QKeySequence("F2"));
    deleteButton = button("Delete", "Delete selected clips", actions, [this] {
        QSet<int> remove;
        for (auto *i : list->selectedItems())
            if (!i->isHidden())
                remove.insert(i->data(Qt::UserRole).toInt());
        auto next = entries;
        std::erase_if(next, [&](auto &e) { return remove.contains(e.index); });
        int focus = next.empty() ? -1 : next.front().index;
        edit(std::move(next), focus, "Delete clips");
    });
    deleteButton->setMinimumHeight(36);
    deleteButton->setShortcut(QKeySequence::Delete);
    renameButton->setIcon(lineIcon(Icon::Rename));
    deleteButton->setIcon(lineIcon(Icon::Delete));
    newClip = button("New Animation…", "New animation", side, [this] { editAnimation(false); });
    newClip->setIcon(lineIcon(Icon::Add));
    editClip = button("Edit as Copy…", "Edit as copy", side, [this] { editAnimation(true); });
    editClip->setIcon(lineIcon(Icon::Rename));
    transferButton = button("Transfer Motion…", "Transfer motion", side, [this] { transferMotion(); });
    transferButton->setIcon(lineIcon(Icon::Transfer));
    combineButton = button("Combine Clips…", "Combine clips", side, [this] { beginCombination(); });
    combineButton->setIcon(lineIcon(Icon::Chain));
    sidePages = new QStackedWidget;
    sidePages->addWidget(panel);
    composer = new CombinePanel;
    sidePages->addWidget(composer);
    split->addWidget(sidePages);
    composer->changed = [this] { updateCombination(); };
    composer->renamed = [this] {
        combined.name = composer->clipName();
        timeline->name = combined.name;
        timeline->update();
    };
    composer->activeChanged = [this] { updateMask(); };
    composer->cancel = [this] { leaveCombination(); };
    composer->create = [this] { createCombination(); };
    split->setStretchFactor(0, 4);
    split->setStretchFactor(1, 1);
    split->setSizes({920, 300});
    auto *transport = new QHBoxLayout;
    outer->addLayout(transport);
    button("⏮", "Start of clip", transport, [this] { seek(0); });
    button("◀", "Previous frame", transport, [this] {
        play(false);
        if (current >= 0)
            seek(timeline->seconds - scene->clips[current].frameStep);
    });
    playButton = button("▶", "Play or pause", transport, [this] { play(!timer.isActive()); });
    playButton->setShortcut(QKeySequence(Qt::Key_Space));
    playButton->setCheckable(true);
    button("▸", "Next frame", transport, [this] {
        play(false);
        if (current >= 0)
            seek(timeline->seconds + scene->clips[current].frameStep);
    });
    button("⏭", "End of clip", transport, [this] {
        play(false);
        seek(timeline->duration);
    });
    loopButton = button("∞  Loop", "Loop playback", transport, [] {});
    loopButton->setCheckable(true);
    loopButton->setChecked(true);
    for (int i = 0; i < transport->count(); ++i) {
        if (auto *b = qobject_cast<QPushButton *>(transport->itemAt(i)->widget())) {
            b->setMinimumSize(42, 35);
            b->setStyleSheet("font-size:12pt;");
        }
    }
    transport->addSpacing(12);
    transport->addWidget(new QLabel("Speed"));
    speed = new QDoubleSpinBox;
    speed->setRange(0.1, 4);
    speed->setSingleStep(0.25);
    speed->setValue(1);
    speed->setSuffix(" ×");
    transport->addWidget(speed);
    transport->addStretch();
    clockLabel = new QLabel;
    transport->addWidget(clockLabel);
    timeline = new Timeline;
    outer->addWidget(timeline);
    timeline->seek = [this](double t) {
        play(false);
        seek(t);
    };
    connect(list, &QListWidget::currentItemChanged, this, [this] { select(true); });
    connect(list, &QListWidget::itemClicked, this, [this] {
        if (!timer.isActive() && list->selectedItems().size() == 1)
            play(true);
    });
    connect(list, &QListWidget::itemSelectionChanged, this, [this] { updateButtons(); });
    connect(search, &QLineEdit::textChanged, this, [this](const QString &q) {
        for (int i = 0; i < list->count(); ++i) {
            auto *item = list->item(i);
            item->setHidden(!item->text().contains(q, Qt::CaseInsensitive));
        }
        updateButtons();
    });
    for (auto [act, key] : {std::pair(history.createUndoAction(this), QKeySequence::Undo),
                            std::pair(history.createRedoAction(this), QKeySequence::Redo)}) {
        act->setShortcut(key);
        historyActions.append(act);
        addAction(act);
        list->addAction(act);
    }
    list->setContextMenuPolicy(Qt::ActionsContextMenu);
    connect(&history, &QUndoStack::cleanChanged, this, [this](bool) { updateButtons(); });
    timer.setInterval(16);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] {
        double t = timeline->seconds + elapsed.restart() * 0.001 * speed->value();
        if (t >= timeline->duration) {
            if (loopButton->isChecked() && timeline->duration > 0)
                t = std::fmod(t, timeline->duration);
            else {
                play(false);
                t = timeline->duration;
            }
        }
        seek(t);
    });
    seek(0);
    updateButtons();
}
QString Window::tempFile() { return temp.filePath(QString("scene-%1.glb").arg(++serial)); }
void Window::updateButtons() {
    bool loaded = bool(scene);
    setWindowTitle((source.isEmpty()
                        ? QString()
                        : QFileInfo(source).fileName() + (history.isClean() ? "" : " *") + " — ") +
                   "SimpleAnimImport");
    fileLabel->setText(QFileInfo(source).fileName() + (history.isClean() ? "" : "  *"));
    fileLabel->setToolTip(QDir::toNativeSeparators(source));
    const bool library = !page && !composing;
    modes->button(1)->setEnabled(loaded && !composing);
    modes->button(2)->setEnabled(loaded && !composing);
    modes->button(3)->setEnabled(loaded && current >= 0 && !composing);
    auto *editor = dynamic_cast<Editor *>(page);
    undoButton->setEnabled(editor ? editor->canUndo() : library && history.canUndo());
    redoButton->setEnabled(editor ? editor->canRedo() : library && history.canRedo());
    undoButton->setToolTip("Undo " + history.undoText() + " (" + QKeySequence(QKeySequence::Undo).toString() +
                           ")");
    redoButton->setToolTip("Redo " + history.redoText() + " (" + QKeySequence(QKeySequence::Redo).toString() +
                           ")");
    if (editor) {
        undoButton->setToolTip("Undo pose edit");
        redoButton->setToolTip("Redo pose edit");
    }
    openButton->setEnabled(library);
    recentButton->setEnabled(library);
    transferButton->setEnabled(loaded && !composing);
    newClip->setEnabled(loaded && !composing);
    editClip->setEnabled(loaded && current >= 0 && !composing);
    combineButton->setEnabled(loaded && current >= 0);
    addButton->setEnabled(loaded && library);
    saveButton->setEnabled(loaded && library);
    exportButton->setEnabled(loaded && library);
    int selected = 0;
    for (auto *i : list->selectedItems())
        if (!i->isHidden())
            ++selected;
    renameButton->setEnabled(selected == 1 && list->currentItem() && !list->currentItem()->isHidden());
    deleteButton->setEnabled(selected > 0);
    playButton->setEnabled(current >= 0);
}
void Window::seek(double t) {
    timeline->seconds = std::clamp(t, 0., timeline->duration);
    timeline->update();
    if (composing)
        view->setPreview(combined, timeline->seconds);
    else
        view->setPose(current, timeline->seconds);
    clockLabel->setText(
        QString("%1 s / %2 s").arg(timeline->seconds, 0, 'f', 2).arg(timeline->duration, 0, 'f', 2));
}
void Window::play(bool on) {
    playButton->setChecked(on && current >= 0 && timeline->duration > 0);
    if (on && current >= 0 && timeline->duration > 0) {
        if (timeline->seconds >= timeline->duration)
            seek(0);
        elapsed.restart();
        timer.start();
        playButton->setText("Ⅱ");
    } else {
        timer.stop();
        playButton->setText("▶");
    }
}
void Window::select(bool autoPlay) {
    play(false);
    auto *i = list->currentItem();
    current = i ? i->data(Qt::UserRole).toInt() : -1;
    view->changeClip(current);
    timeline->name = i ? i->text() : QString();
    timeline->duration = current >= 0 ? scene->clips.at(current).duration : 0;
    seek(0);
    if (autoPlay)
        play(true);
    updateButtons();
}
void Window::refresh(int focus) {
    QSignalBlocker block(list);
    list->clear();
    int row = -1;
    for (auto &e : entries) {
        auto *i = new QListWidgetItem(lineIcon(Icon::Clip), e.name, list);
        i->setData(Qt::UserRole, e.index);
        i->setHidden(!e.name.contains(search->text(), Qt::CaseInsensitive));
        if (e.index == focus)
            row = list->count() - 1;
    }
    list->setCurrentRow(row);
    select(false);
}
void Window::edit(std::vector<Entry> next, int focus, const QString &label) {
    auto prior = entries;
    int old = current;
    history.push(new Change(
        label,
        [this, next, focus] {
            entries = next;
            refresh(focus);
        },
        [this, prior, old] {
            entries = prior;
            refresh(old);
        }));
}
bool Window::discard() {
    if (history.isClean())
        return true;
    auto choice = QMessageBox::question(this, "Unsaved Changes", "Save your clip changes?",
                                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    return choice == QMessageBox::Discard || (choice == QMessageBox::Save && save(false));
}
void Window::keyPressEvent(QKeyEvent *event) {
    if (!page && !composing && !busy && event->matches(QKeySequence::Undo)) {
        history.undo();
        event->accept();
        return;
    }
    if (!page && !composing && !busy && event->matches(QKeySequence::Redo)) {
        history.redo();
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}
void Window::closeEvent(QCloseEvent *e) {
    if (page && (busy || !leavePage())) {
        e->ignore();
        return;
    }
    if (composing && !busy) {
        if (QMessageBox::question(this, "Combine Clips", "Discard this combination and close?",
                                  QMessageBox::Discard | QMessageBox::Cancel) != QMessageBox::Discard) {
            e->ignore();
            return;
        }
        leaveCombination();
    }
    if (busy || !discard())
        e->ignore();
    else
        e->accept();
}
QJsonObject Window::job(QJsonObject req, const QString &label) {
    if (!temp.isValid())
        throw std::runtime_error("Cannot create a temporary workspace");
    const QString request = temp.filePath("request.json"), reply = temp.filePath("reply.json");
    QFile::remove(reply);
    QFile file(request);
    QByteArray data = QJsonDocument(req).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
        throw std::runtime_error("Cannot prepare import request");
    file.close();
    auto blender = qEnvironmentVariable("SIMPLEANIM_BLENDER", "blender");
    QString script = QCoreApplication::applicationDirPath() + "/io/worker.py";
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("BLENDER_USER_RESOURCES", temp.filePath("blender"));
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    proc.setProcessEnvironment(env);
    QProgressDialog progress(label, "Cancel", 0, 0, this);
    progress.setWindowTitle("SimpleAnimImport");
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    QEventLoop loop;
    connect(&proc, &QProcess::finished, &loop, &QEventLoop::quit);
    connect(&progress, &QProgressDialog::canceled, &proc, [&] { proc.kill(); });
    proc.start(blender, {"--background", "--factory-startup", "--disable-autoexec", "--python-exit-code", "1",
                         "--python", script, "--", request, reply});
    if (!proc.waitForStarted())
        throw std::runtime_error("Cannot start Blender. Set SIMPLEANIM_BLENDER to its executable.");
    if (proc.state() != QProcess::NotRunning) {
        progress.show();
        loop.exec();
    }
    if (progress.wasCanceled())
        throw std::runtime_error("Operation cancelled");
    QFile response(reply);
    if (proc.exitCode() != 0 || !response.open(QIODevice::ReadOnly))
        throw std::runtime_error(
            ("Blender could not finish.\n" + QString::fromUtf8(proc.readAll()).right(1600)).toStdString());
    QJsonParseError error;
    auto result = QJsonDocument::fromJson(response.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !result.isObject())
        throw std::runtime_error("Invalid Blender reply");
    auto ob = result.object();
    if (ob.contains("error"))
        throw std::runtime_error(ob["error"].toString().toStdString());
    return ob;
}
void Window::openModel(QString path) {
    if (page || composing || busy || !discard())
        return;
    QScopedValueRollback guard(busy, true);
    play(false);
    auto output = tempFile();
    try {
        job({{"operation", "open"}, {"source", path}, {"output", output}},
            "Opening " + QFileInfo(path).fileName() + "…");
        auto loaded = std::make_shared<Scene>(Scene::read(output));
        history.clear();
        entries.clear();
        source = QFileInfo(path).absoluteFilePath();
        rememberModel(source);
        if (!base.isEmpty())
            QFile::remove(base);
        base = output;
        scene = loaded;
        search->clear();
        view->setScene(scene, true);
        for (size_t i = 0; i < scene->clips.size(); ++i)
            entries.push_back({int(i), scene->clips[i].name});
        refresh(entries.empty() ? -1 : 0);
    } catch (const std::exception &e) {
        QFile::remove(output);
        message(this, e);
    }
}
void Window::chooseAdd() {
    auto paths = chooseFiles(this, "Add Animations", QFileInfo(source).absolutePath(), true);
    if (!paths.isEmpty())
        add(paths);
}
QJsonObject Window::mappingDialog(const QJsonObject &report, bool &accepted) {
    QDialog dialog(this);
    dialog.setWindowTitle("Match Skeleton");
    dialog.resize(570, 580);
    QVBoxLayout layout(&dialog);
    layout.addWidget(
        new QLabel("Match the source bones to this character. This mapping is saved for this rig pair."));
    QStringList issues;
    for (auto i : report["issues"].toArray())
        issues << i.toString();
    auto *reason = new QLabel("Review: " + issues.join(", "));
    reason->setWordWrap(true);
    layout.addWidget(reason);
    QTableWidget table;
    table.setColumnCount(2);
    table.setHorizontalHeaderLabels({"Source bone", "Target bone"});
    table.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    layout.addWidget(&table);
    auto src = report["sourceBones"].toObject(), dst = report["targetBones"].toObject(),
         automatic = report["mapping"].toObject();
    for (auto it = src.begin(); it != src.end(); ++it) {
        int row = table.rowCount();
        table.insertRow(row);
        auto *cell = new QTableWidgetItem(it.value().toString());
        cell->setData(Qt::UserRole, it.key());
        cell->setFlags(Qt::ItemIsEnabled);
        table.setItem(row, 0, cell);
        auto *combo = new QComboBox;
        combo->addItem("Skip", -1);
        for (auto j = dst.begin(); j != dst.end(); ++j)
            combo->addItem(j.value().toString(), j.key().toInt());
        combo->setCurrentIndex(combo->findData(automatic.value(it.key()).toInt(-1)));
        table.setCellWidget(row, 1, combo);
    }
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addWidget(&buttons);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    accepted = dialog.exec() == QDialog::Accepted;
    QJsonObject result;
    for (int i = 0; i < table.rowCount(); ++i)
        result[table.item(i, 0)->data(Qt::UserRole).toString()] =
            static_cast<QComboBox *>(table.cellWidget(i, 1))->currentData().toInt();
    return result;
}
void Window::add(QStringList paths) {
    if (busy || !scene || paths.isEmpty())
        return;
    QScopedValueRollback guard(busy, true);
    play(false);
    QStringList files;
    for (auto &path : paths) {
        QFileInfo info(path);
        if (info.isDir()) {
            QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
            QStringList batch;
            while (it.hasNext()) {
                auto candidate = it.next();
                auto ext = it.fileInfo().suffix().toLower();
                if ((ext == "fbx" || ext == "glb" || ext == "gltf") &&
                    QFileInfo(candidate).canonicalFilePath() != QFileInfo(source).canonicalFilePath())
                    batch << candidate;
            }
            batch.sort(Qt::CaseInsensitive);
            files += batch;
        } else
            files << path;
    }
    files.removeDuplicates();
    if (files.isEmpty())
        return;
    QString working = base;
    std::vector<Entry> added;
    QStringList warnings;
    QSettings settings;
    auto profiles = QJsonDocument::fromJson(settings.value("boneMappings").toByteArray()).object();
    QSet<QString> used;
    for (auto &e : entries)
        used.insert(e.name.toCaseFolded());
    try {
        for (int i = 0; i < files.size(); ++i) {
            auto output = tempFile();
            QJsonObject req{
                {"operation", "add"}, {"source", files[i]}, {"base", working}, {"output", output}};
            QString filename = QFileInfo(files[i]).fileName();
            try {
                QJsonObject res;
                for (;;) {
                    req["profiles"] = profiles;
                    res = job(req,
                              QString("Binding %1 (%2 of %3)…").arg(filename).arg(i + 1).arg(files.size()));
                    if (!res["mappingRequired"].toBool())
                        break;
                    bool accepted = false;
                    auto map = mappingDialog(res, accepted);
                    if (!accepted)
                        throw std::runtime_error("Bone mapping skipped");
                    profiles[res["signature"].toString()] = map;
                }
                settings.setValue("boneMappings", QJsonDocument(profiles).toJson(QJsonDocument::Compact));
                for (auto v : res["added"].toArray()) {
                    auto clip = v.toObject();
                    auto name = uniqueName(clip["name"].toString(), used);
                    used.insert(name.toCaseFolded());
                    added.push_back({clip["index"].toInt(), name});
                }
                QStringList skipped;
                for (auto b : res["skipped"].toArray())
                    skipped << b.toString();
                if (!skipped.isEmpty())
                    warnings << filename + " — Unmapped bones: " + skipped.join(", ");
                if (working != base)
                    QFile::remove(working);
                working = output;
            } catch (const std::exception &e) {
                QFile::remove(output);
                if (QString::fromUtf8(e.what()) == "Operation cancelled")
                    throw;
                warnings << filename + " — " + QString::fromUtf8(e.what());
            }
        }
        if (added.empty())
            throw std::runtime_error(warnings.join("\n").toStdString());
        QDialog dialog(this);
        dialog.setWindowTitle("Add Animations");
        dialog.resize(530, 400);
        QVBoxLayout layout(&dialog);
        layout.addWidget(new QLabel("Choose the takes to add and edit their clip names."));
        QTableWidget table;
        table.setColumnCount(1);
        table.setHorizontalHeaderLabels({"Clip name"});
        table.horizontalHeader()->setStretchLastSection(true);
        for (auto &e : added) {
            int row = table.rowCount();
            table.insertRow(row);
            auto *item = new QTableWidgetItem(e.name);
            item->setCheckState(Qt::Checked);
            table.setItem(row, 0, item);
        }
        layout.addWidget(&table);
        if (!warnings.isEmpty()) {
            auto *details = new QPlainTextEdit(warnings.join("\n"));
            details->setReadOnly(true);
            details->setMaximumHeight(80);
            layout.addWidget(details);
        }
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout.addWidget(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        auto next = entries;
        int focus = -1;
        for (;;) {
            if (!dialog.exec()) {
                QFile::remove(working);
                return;
            }
            next = entries;
            used.clear();
            for (auto &e : entries)
                used.insert(e.name.toCaseFolded());
            focus = -1;
            bool valid = true;
            for (int i = 0; i < table.rowCount(); ++i) {
                auto *item = table.item(i, 0);
                if (item->checkState() != Qt::Checked)
                    continue;
                auto name = item->text().trimmed();
                if (name.isEmpty() || used.contains(name.toCaseFolded())) {
                    valid = false;
                    break;
                }
                used.insert(name.toCaseFolded());
                if (focus < 0)
                    focus = added[i].index;
                next.push_back({added[i].index, name});
            }
            if (valid)
                break;
            QMessageBox::information(this, "Clip Names", "Give each selected clip a unique, nonempty name.");
        }
        if (focus < 0) {
            QFile::remove(working);
            return;
        }
        auto loaded = std::make_shared<Scene>(Scene::read(working));
        QFile::remove(base);
        base = working;
        scene = loaded;
        view->setScene(scene, false);
        search->clear();
        edit(std::move(next), focus, "Add animations");
        play(true);
    } catch (const std::exception &e) {
        if (working != base)
            QFile::remove(working);
        message(this, e);
    }
}
bool Window::save(bool exporting) {
    if (busy || !scene)
        return false;
    QString path = source;
    QSet<int> selected;
    if (exporting) {
        for (auto *i : list->selectedItems())
            if (!i->isHidden())
                selected.insert(i->data(Qt::UserRole).toInt());
        QDialog dialog(this);
        dialog.setWindowTitle("Export Character");
        QFormLayout layout(&dialog);
        QComboBox profile;
        profile.addItem("Godot · Binary glTF (.glb)", "glb");
        profile.addItem("Unity · FBX (.fbx)", "fbx");
        layout.addRow("Format", &profile);
        QComboBox scope;
        scope.addItem(QString("All clips (%1)").arg(entries.size()));
        if (!selected.isEmpty())
            scope.addItem(QString("Selected clips (%1)").arg(selected.size()));
        layout.addRow("Animations", &scope);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layout.addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (!dialog.exec())
            return false;
        if (scope.currentIndex() == 0)
            selected.clear();
        auto ext = profile.currentData().toString();
        QFileDialog dest(this, "Export Character", QFileInfo(source).absolutePath(),
                         "Character (*." + ext + ")");
        dest.setOption(QFileDialog::DontUseNativeDialog);
        dest.setAcceptMode(QFileDialog::AcceptSave);
        dest.setDefaultSuffix(ext);
        dest.selectFile(QFileInfo(source).completeBaseName() + "-animated." + ext);
        if (!runPicker(dest))
            return false;
        path = dest.selectedFiles().value(0);
        if (QFileInfo(path).suffix().compare(ext, Qt::CaseInsensitive)) {
            QMessageBox::warning(this, "Export Character", "The filename must end in ." + ext);
            return false;
        }
    }
    QScopedValueRollback guard(busy, true);
    play(false);
    QJsonArray items;
    for (auto &e : entries)
        if (selected.isEmpty() || selected.contains(e.index))
            items.append(QJsonObject{{"index", e.index}, {"name", e.name}});
    try {
        job({{"operation", "save"}, {"base", base}, {"output", path}, {"clips", items}},
            "Writing and checking " + QFileInfo(path).fileName() + "…");
        if (!exporting)
            history.setClean();
        statusBar()->showMessage("Saved " + QDir::toNativeSeparators(path), 5000);
        return true;
    } catch (const std::exception &e) {
        message(this, e);
        return false;
    }
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if (!page && !composing && !busy && e->mimeData()->hasUrls())
        e->acceptProposedAction();
}
void Window::dropEvent(QDropEvent *e) {
    QStringList paths;
    for (auto &u : e->mimeData()->urls())
        if (u.isLocalFile())
            paths << u.toLocalFile();
    if (page || paths.isEmpty() || composing || busy)
        return;
    if (!scene) {
        openModel(paths.takeFirst());
        if (!scene)
            return;
    }
    if (!paths.isEmpty())
        add(paths);
}

QString Window::writeClips(const QString &input, const std::vector<Clip> &clips) {
    QJsonArray staged;
    std::vector<std::unique_ptr<QTemporaryFile>> files;
    for (const Clip &clip : clips) {
        auto file = std::make_unique<QTemporaryFile>(temp.filePath("clip-XXXXXX"));
        if (!file->open())
            throw std::runtime_error("Cannot stage animation");
        auto tracks = writeClipTracks(*file, clip);
        if (!file->flush())
            throw std::runtime_error("Cannot flush animation");
        file->close();
        staged.append(QJsonObject{{"samples", file->fileName()}, {"name", clip.name}, {"tracks", tracks}});
        files.push_back(std::move(file));
    }
    auto output = tempFile();
    job({{"operation", "combine"}, {"base", input}, {"output", output}, {"clips", staged}},
        "Creating animation clips…");
    return output;
}
void Window::publishClips(const QString &input, const std::vector<Clip> &clips) {
    if (clips.empty())
        return;
    auto output = writeClips(input, clips);
    auto loaded = std::make_shared<Scene>(Scene::read(output));
    int focus = scene->clips.size();
    if (loaded->clips.size() != focus + clips.size())
        throw std::runtime_error("Unexpected number of clips");
    auto next = entries;
    for (int i = 0; i < int(clips.size()); i++)
        next.push_back({focus + i, clips[i].name});
    if (input == base) {
        QFile::remove(base);
        base = output;
        scene = loaded;
        view->setScene(scene, false);
        search->clear();
        edit(std::move(next), focus, "Create animation");
        play(true);
        return;
    }
    // A transfer can add meshes. Swap complete working documents on undo and redo.
    struct Document {
        QString file;
        std::shared_ptr<Scene> model;
        std::vector<Entry> items;
        int selected;
    };
    auto other = std::make_shared<Document>(Document{output, loaded, next, focus});
    auto swapDocument = [this, other] {
        play(false);
        std::swap(base, other->file);
        std::swap(scene, other->model);
        std::swap(entries, other->items);
        int index = std::exchange(other->selected, current);
        view->setScene(scene, true);
        search->clear();
        refresh(index);
        view->frame();
    };
    history.push(new Change("Transfer motion and parts", swapDocument, swapDocument));
    play(true);
}
void Window::editAnimation(bool copy) {
    if (page || !scene || busy || composing)
        return;
    QScopedValueRollback guard(busy, true);
    bool playing = timer.isActive();
    play(false);
    QStringList names;
    for (auto &entry : entries)
        names << entry.name;
    Clip initial;
    initial.duration = 1;
    bool corrections = false;
    if (!copy && current >= 0) {
        bool ok = false;
        QStringList options = {"Rest pose", "Current frame", "Copy selected clip", "Correct selected clip"};
        auto option = QInputDialog::getItem(this, "New Animation", "Start from", options, 0, false, &ok);
        if (!ok) {
            play(playing);
            return;
        }
        corrections = option == options[3];
        copy = corrections || option == options[2];
        if (option == options[1]) {
            for (auto &ch : scene->clips[current].channels) {
                auto v = ch.sample(timeline->seconds + scene->clips[current].start);
                initial.channels.push_back({ch.node, ch.path, "LINEAR", {0}, {v}});
            }
        }
    }
    if (copy && current >= 0)
        initial = scene->clips[current];
    QSet<QString> used;
    for (auto &n : names)
        used.insert(n.toCaseFolded());
    initial.name = uniqueName(copy ? list->currentItem()->text() + " Copy" : "New Animation", used);
    auto *editor =
        new Editor(workspaces, std::make_shared<Scene>(*scene), std::move(initial), names, corrections);
    editor->create = [this](const Clip &clip) { publishClips(base, {clip}); };
    editor->historyChanged = [this, editor] {
        undoButton->setEnabled(editor->canUndo());
        redoButton->setEnabled(editor->canRedo());
    };
    enterPage(editor, 1, editor->views(), playing);
}
void Window::transferMotion() {
    if (page || !scene || busy || composing)
        return;
    bool playing = timer.isActive();
    play(false);
    QStringList names;
    for (auto &entry : entries)
        names << entry.name;
    struct Session {
        QString working;
        QStringList temporary;
        ~Session() {
            for (auto &file : temporary)
                QFile::remove(file);
        }
    };
    auto session = std::make_shared<Session>();
    session->working = base;
    auto *transfer = new TransferDialog(workspaces, source, std::make_shared<Scene>(*scene), names,
                                        [this, session](QString file, bool parts) {
                                            auto out = tempFile();
                                            session->temporary << out;
                                            job({{"operation", parts ? "attach" : "motion"},
                                                 {"source", file},
                                                 {"base", base},
                                                 {"output", out}},
                                                "Opening " + QFileInfo(file).fileName() + "…");
                                            auto model = std::make_shared<Scene>(Scene::read(out, !parts));
                                            if (parts)
                                                session->working = out;
                                            return model;
                                        });
    transfer->create = [this, session](const std::vector<Clip> &clips) {
        publishClips(session->working, clips);
    };
    enterPage(transfer, 2, nullptr, playing);
}
void Window::fixMotion() {
    if (page || !scene || busy || composing || current < 0)
        return;
    bool playing = timer.isActive();
    play(false);
    QList<QPair<int, QString>> clips;
    for (auto &entry : entries)
        clips.append({entry.index, entry.name});
    auto *fix = new InPlacePage(workspaces, std::make_shared<Scene>(*scene), clips, current);
    fix->create = [this](const Clip &clip) { publishClips(base, {clip}); };
    enterPage(fix, 3, fix->grid, playing);
}
void Window::enterPage(QDialog *widget, int mode, ViewGrid *grid, bool resume) {
    page = widget;
    page->setProperty("workspaceMode", mode);
    activeGrid = grid;
    modes->button(mode)->setChecked(true);
    for (auto *action : historyActions)
        removeAction(action);
    workspaces->addWidget(page);
    workspaces->setCurrentWidget(page);
    viewerGrid->enableControls(grid != nullptr);
    if (grid)
        grid->setQuad(viewerGrid->isQuad());
    updateButtons();
    connect(widget, &QDialog::finished, this, [this, widget, resume](int result) {
        if (widget != page)
            return;
        page = nullptr;
        activeGrid = nullptr;
        workspaces->setCurrentIndex(0);
        workspaces->removeWidget(widget);
        widget->deleteLater();
        modes->button(0)->setChecked(true);
        viewerGrid->enableControls(true);
        for (auto *action : historyActions)
            addAction(action);
        updateButtons();
        if (!result)
            play(resume);
    });
}
bool Window::leavePage() {
    if (!page)
        return true;
    auto *edit = dynamic_cast<Editor *>(page);
    auto *transfer = dynamic_cast<TransferDialog *>(page);
    if ((edit && edit->canUndo()) || (transfer && transfer->hasSource())) {
        if (QMessageBox::question(this, "Leave workspace", "Discard this draft and leave the workspace?",
                                  QMessageBox::Discard | QMessageBox::Cancel) != QMessageBox::Discard)
            return false;
    }
    page->reject();
    return true;
}
void Window::switchPage(int mode) {
    int previous = page ? page->property("workspaceMode").toInt() : 0;
    if (mode == previous)
        return;
    modes->button(previous)->setChecked(true);
    if (!scene || busy || composing || !leavePage())
        return;
    if (mode == 1)
        editAnimation(current >= 0);
    if (mode == 2)
        transferMotion();
    if (mode == 3)
        fixMotion();
}
