#include "editor.h"
#include "view_grid.h"
#include "icons.h"
#include <cmath>

namespace {
QPushButton *action(QBoxLayout *bar, QString name, std::function<void()> fn, bool toggle = false) {
    auto *b = new QPushButton(name);
    b->setCheckable(toggle);
    b->setToolTip(name);
    b->setAccessibleName(name);
    b->setAutoDefault(false);
    bar->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, std::move(fn));
    return b;
}
QDoubleSpinBox *spin(double lo, double hi, int decimals = 3) {
    auto *f = new QDoubleSpinBox;
    f->setDecimals(decimals);
    f->setRange(lo, hi);
    f->setButtonSymbols(QAbstractSpinBox::NoButtons);
    f->setKeyboardTracking(false);
    f->setAlignment(Qt::AlignCenter);
    f->setMinimumWidth(54);
    f->setMaximumWidth(92);
    f->setSingleStep(decimals ? .1 : 1);
    return f;
}
void showNumber(QDoubleSpinBox *f, double value) {
    QSignalBlocker block(f);
    f->setValue(value);
}
} // namespace
Editor::Editor(QWidget *parent, std::shared_ptr<Scene> model, Clip initial, QStringList names,
               bool corrections)
    : WorkspacePage(parent, 1), scene(std::move(model)), used(names) {
    setWindowTitle("Edit Animation");

    draft.clip = std::move(initial);
    for (auto &c : draft.clip.channels)
        for (float &t : c.time)
            t -= draft.clip.start;
    draft.clip.start = 0;
    if (draft.clip.duration < .0001f)
        draft.clip.duration = 1;
    if (corrections) {
        original = draft.clip;
        draft.clip.channels.clear();
        setWindowTitle("Edit Animation · Correction layer");
    }
    // Tracks owns a reference to the scene even when there are no tracks yet.
    if (!scene)
        scene = std::make_shared<Scene>();
    build();
    if (scene->order.empty())
        return;
    length->setEnabled(!original);
    if (original)
        length->setToolTip("The correction layer uses the source clip length.");
    auto joints = jointsOf(*scene);
    int first = -1;
    for (int i : scene->order)
        if (joints.contains(i)) {
            if (first < 0)
                first = i;
            if (limbTip(*scene, i) && scene->nodes[i].name.startsWith("R_")) {
                first = i;
                break;
            }
        }
    if (first < 0)
        first = scene->order.front();
    pick({first, -1});
    grid->frameAll();
}
void Editor::build() {
    setStyleSheet("QPushButton,QComboBox,QLineEdit,QDoubleSpinBox{padding:5px 7px;} "
                  "QFrame#inspector{background:#22262d;} QFrame#inspector QLabel{background:transparent;}");
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(5, 5, 5, 5);
    auto *split = new QSplitter(Qt::Vertical);
    layout->addWidget(split);
    auto *top = new QWidget;
    split->addWidget(top);
    auto *topRow = new QHBoxLayout(top);
    topRow->setContentsMargins(0, 0, 0, 0);
    auto *left = new QVBoxLayout;
    topRow->addLayout(left, 1);
    auto *bar = new QHBoxLayout;
    left->addLayout(bar);
    grid = new ViewGrid;
    view = grid->main;
    left->addWidget(grid, 1);

    view->editingMask = view->poseBones = !scene->order.empty();
    view->meshMask = false;
    if (!scene->order.empty())
        view->setScene(scene, true);
    view->setToolTip(
        "Select a bone or drag its handles · Alt-drag or middle-drag to orbit · Shift-middle-drag to pan");
    auto *displayGroup = new QButtonGroup(this);
    for (int i = 0; i < 2; i++) {
        auto *b = action(
            bar, i ? "Bones" : "Mesh",
            [this, i] {
                view->meshMask = !i;
                view->refreshMask();
            },
            true);
        b->setIcon(lineIcon(i ? Icon::Skeleton : Icon::Mesh));
        displayGroup->addButton(b);
        b->setChecked(i);
    }
    auto *selectionGroup = new QButtonGroup(this);
    for (int k = 0; k < 3; k++) {
        auto *b = action(bar, "", [this, k] { view->selectionTool = View::SelectionTool(k); }, true);
        b->setIcon(lineIcon(k == 0 ? Icon::Orbit : k == 1 ? Icon::Box : Icon::Lasso));
        auto label = QStringList{"Pick", "Box", "Lasso"}[k];
        b->setToolTip(label);
        b->setAccessibleName(label);
        selectionGroup->addButton(b);
        b->setChecked(!k);
    }
    auto *toolGroup = new QButtonGroup(this);
    for (int i = 0; i < 3; i++) {
        tools[i] = action(bar, QStringList{"Move", "Rotate", "Scale"}[i], [this, i] { setTool(i); }, true);
        tools[i]->setIcon(lineIcon(i == 0 ? Icon::Pan : i == 1 ? Icon::Rotate : Icon::Scale));
        tools[i]->setToolTip(tools[i]->text() + " (" + QString("GRS").mid(i, 1) + ")");
        toolGroup->addButton(tools[i]);
    }
    tools[1]->setChecked(true);
    space = new QComboBox;
    space->addItems({"Local", "World"});
    space->setToolTip("Transform orientation");
    bar->addWidget(space);
    connect(space, &QComboBox::currentIndexChanged, this, [this] { view->refreshMask(); });
    auto *front = action(
        bar, "In Front",
        [this] {
            view->inFront = !view->inFront;
            view->refreshMask();
        },
        true);
    front->setIcon(lineIcon(Icon::Front));
    front->setChecked(true);
    auto *chain = action(
        bar, "Selected chain",
        [this] {
            view->chain = !view->chain;
            view->refreshMask();
        },
        true);
    chain->setIcon(lineIcon(Icon::Chain));
    bar->addStretch();
    view->picked = [this](QSet<int> hits, Qt::KeyboardModifiers mods, bool) {
        if (hits.empty())
            return;
        if (mods & Qt::ControlModifier)
            selection.subtract(hits);
        else if (mods & Qt::ShiftModifier)
            selection.unite(hits);
        else
            selection = hits;
        if (selection.empty())
            selection = {tracks->current.node};
        pick({*selection.begin(), -1}, false);
    };
    view->drawing = [this](bool begin) {
        if (begin)
            setPlaying(false);
    };
    view->overlayDraw = [this](View &v, QPainter &p) {
        if (tracks->current.node >= 0)
            gizmo(v).draw(p);
    };
    if (!scene->order.empty())
        view->toolEvent = [this](View &v, QEvent *e) { return eventOnView(v, e); };
    auto *panel = new QFrame;
    panel->setObjectName("inspector");
    panel->setFixedWidth(359);
    auto *inspector = new QVBoxLayout(panel);
    inspector->setContentsMargins(14, 12, 14, 12);
    auto *title = new QLabel("Edit Animation");
    title->setStyleSheet("font-size:20px;font-weight:bold;");
    inspector->addWidget(title);
    auto *timing = new QHBoxLayout;
    inspector->addLayout(timing);
    timing->addWidget(new QLabel("Length"));
    length = spin(.001, 3600);
    length->setSuffix(" s");
    timing->addWidget(length);
    timing->addWidget(new QLabel("Frame rate"));
    fps = spin(1, 240, 0);
    fps->setSuffix(" fps");
    timing->addWidget(fps);
    connect(length, &QDoubleSpinBox::valueChanged, this, [this](double n) {
        if (!settle()) {
            showNumber(length, draft.clip.duration);
            return;
        }
        record();
        auto &clip = draft.clip;
        float ratio = n / clip.duration;
        for (auto &c : clip.channels) {
            for (float &t : c.time)
                t *= ratio;
            if (c.interpolation == "CUBICSPLINE")
                for (size_t k = 0; k < c.values.size(); k++)
                    if (k % 3 != 1)
                        c.values[k] /= ratio;
        }
        clip.duration = n;
        tracks->seconds *= ratio;
        tracks->keys.clear();
        refresh();
    });
    connect(fps, &QDoubleSpinBox::valueChanged, this, [this](double n) {
        record();
        draft.clip.frameStep = 1 / n;
        refresh();
    });
    jointName = new QLabel;
    jointName->setStyleSheet("font-size:17px;color:#30d5fa;font-weight:bold;");
    inspector->addWidget(jointName);
    inspector->addWidget(new QLabel("Pose offset"));
    for (int k = 0; k < 3; k++) {
        auto *row = new QHBoxLayout;
        inspector->addLayout(row);
        auto *l = new QLabel(properties[k]);
        l->setFixedWidth(70);
        row->addWidget(l);
        for (int j = 0; j < 3; j++) {
            auto *f = fields[k][j] = spin(k == 2 ? .0001 : -1e6, 1e6, 4);
            f->setFixedWidth(65);
            f->setAccessibleName(properties[k] + " " + QString("XYZ").mid(j, 1));
            f->setToolTip(f->accessibleName());
            f->setStyleSheet(QString("border-left:2px solid %1;padding:4px 1px;")
                                 .arg(QStringList{"#f45168", "#8cce43", "#4595ff"}[j]));
            if (k == 1) {
                f->setSuffix("°");
                f->setDecimals(2);
                f->setSingleStep(1);
            }
            row->addWidget(f);
            connect(f, &QDoubleSpinBox::valueChanged, this, [this, k, j](double n) { editValue(k, j, n); });
        }
        diamonds[k] = action(row, "◇", [this, k] { insert({tracks->current.node, k}); });
        diamonds[k]->setToolTip("Key " + properties[k]);
        diamonds[k]->setAccessibleName(diamonds[k]->toolTip());
    }
    auto *ik = new QHBoxLayout;
    inspector->addLayout(ik);
    direct = action(ik, "Direct offset", [] {}, true);
    connect(direct, &QPushButton::toggled, this, [this] { refresh(); });
    direct->setToolTip("Translate the joint directly instead of solving the limb");
    ik->addWidget(new QLabel("Bend"));
    pole = spin(-180, 180, 1);
    pole->setSuffix("°");
    pole->setSingleStep(5);
    pole->setToolTip("Elbow or knee pole angle for the next move");
    ik->addWidget(pole);
    auto *edits = new QHBoxLayout;
    inspector->addLayout(edits);
    action(edits, "Reset pose", [this] {
        record();
        for (int i : selection)
            for (int k = 0; k < 3; k++)
                draft.pending.erase({i, k});
        refresh();
    });
    action(edits, "Insert Key   I", [this] { insert(tracks->current); });
    auto *options = new QHBoxLayout;
    inspector->addLayout(options);
    action(options, "Match First Pose", [this] { matchFirst(); });
    action(options, "Undo", [this] { history(false); });
    action(options, "Redo", [this] { history(true); });
    notice = new QLabel;
    notice->setStyleSheet("color:#ffc560;");
    notice->setWordWrap(true);
    inspector->addWidget(notice);
    inspector->addStretch();
    auto *end = new QHBoxLayout;
    end->setContentsMargins(12, 0, 14, 5);
    auto *cancel = action(end, "Cancel", [this] { reject(); });
    auto *done = action(end, "Create Clip", [this] { finish(); });
    done->setStyleSheet("background:#2377c9;font-weight:bold;");
    end->setStretch(1, 2);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(panel);
    scroll->setFixedWidth(376);
    auto *rightColumn = new QVBoxLayout;
    rightColumn->addWidget(scroll, 1);
    rightColumn->addLayout(end);
    topRow->addLayout(rightColumn);
    auto *lower = new QWidget;
    split->addWidget(lower);
    auto *bottom = new QVBoxLayout(lower);
    bottom->setContentsMargins(0, 0, 0, 0);
    auto *transport = new QHBoxLayout;
    bottom->addLayout(transport);
    action(transport, "|◀", [this] { seek(0); });
    action(transport, "◀", [this] { seek(tracks->seconds - draft.clip.frameStep); });
    play = action(transport, "▶", [this] { setPlaying(!timer.isActive()); });
    action(transport, "▶|", [this] { seek(tracks->seconds + draft.clip.frameStep); });
    loop = action(transport, "Loop", [] {}, true);
    loop->setChecked(true);
    name = new QLineEdit(draft.clip.name);
    name->setAccessibleName("Clip name");
    name->setPlaceholderText("Clip name");
    transport->addWidget(name, 1);
    position = new QLabel;
    transport->addWidget(position);
    transport->addStretch();
    auto *snap = new QComboBox;
    snap->addItems({"Snap   1 frame", "Snap   2 frames", "Snap   5 frames", "Snap   Off"});
    transport->addWidget(snap);
    connect(snap, &QComboBox::currentIndexChanged, this,
            [this](int i) { tracks->snap = QList<float>{1, 2, 5, 0}[i]; });
    automatic = action(
        transport, "Auto Key   Off",
        [this] { automatic->setText(automatic->isChecked() ? "Auto Key   On" : "Auto Key   Off"); }, true);
    action(transport, "◆   Insert Key   I", [this] { insert(tracks->current); });
    tracks = new Tracks(*scene, draft.clip);
    bottom->addWidget(tracks, 1);
    auto *trackActions = new QWidget(tracks->viewport());
    auto *ta = new QHBoxLayout(trackActions);
    ta->setContentsMargins(4, 3, 4, 3);
    action(ta, "＋ Add Track", [this] { addTrack(); });
    auto *filter = new QLineEdit;
    filter->setPlaceholderText("Filter tracks");
    filter->setFixedWidth(105);
    ta->addWidget(filter);
    trackActions->adjustSize();
    connect(filter, &QLineEdit::textChanged, this, [this](QString q) {
        tracks->filter = q;
        tracks->rebuild();
    });
    auto *footer = new QHBoxLayout;
    bottom->addLayout(footer);
    propertyName = new QLabel;
    footer->addWidget(propertyName);
    for (int j = 0; j < 3; j++) {
        footer->addWidget(new QLabel(QString("XYZ").mid(j, 1)));
        values[j] = spin(-1e6, 1e6, 4);
        footer->addWidget(values[j]);
        connect(values[j], &QDoubleSpinBox::valueChanged, this,
                [this, j](double v) { fields[tool][j]->setValue(v); });
    }
    footer->addStretch();
    auto *scope = new QComboBox;
    scope->addItems({"All tracks", "Selected bones"});
    footer->addWidget(scope);
    connect(scope, &QComboBox::currentIndexChanged, this, [this](int i) {
        tracks->onlySelected = i;
        tracks->rebuild(true);
    });
    auto *zoom = new QSlider(Qt::Horizontal);
    zoom->setRange(1, 40);
    zoom->setFixedWidth(160);
    footer->addWidget(zoom);
    connect(zoom, &QSlider::valueChanged, this, [this](int x) {
        tracks->zoom = x;
        tracks->rebuild();
    });
    split->setSizes({590, 410});
    if (scene->order.empty()) {
        waitForInput(cancel);
        tracks->setEnabled(false);
        jointName->setText("No bone selected");
        propertyName->setText("No bone selected   ›   Rotation");
        showNumber(length, draft.clip.duration);
        showNumber(fps, 1.f / draft.clip.frameStep);
        position->setText(QString("Frame   0 / %1      0.00 s")
                              .arg(qRound(draft.clip.duration / draft.clip.frameStep)));
        for (auto *field : fields[2])
            showNumber(field, 1);
        return;
    }
    tracks->seek = [this](float t) { return seek(t); };
    tracks->choose = [this](TrackId id) { pick(id); };
    tracks->insert = [this](TrackId id) { insert(id); };
    tracks->moveKeys = [this](float delta) { keyCommand("Move", delta); };
    tracks->command = [this](QString s) { keyCommand(s); };
    tracks->interpolation = [this](TrackId id, QString mode) {
        record();
        auto &c = addChannel(draft.clip, id);
        if (c.interpolation == "CUBICSPLINE") {
            std::vector<QVector4D> v;
            for (size_t i = 1; i < c.values.size(); i += 3)
                v.push_back(c.values[i]);
            c.values = std::move(v);
        }
        c.interpolation = mode;
        refresh();
    };
    timer.setInterval(16);
    connect(&timer, &QTimer::timeout, this, [this] {
        auto &c = draft.clip;
        float t = tracks->seconds + elapsed.restart() / 1000.f;
        if (t >= c.duration) {
            if (loop->isChecked())
                t = std::fmod(t, c.duration);
            else {
                t = c.duration;
                setPlaying(false);
            }
        }
        tracks->seconds = t;
        refresh();
    });
}
void Editor::setTool(int k) {
    tool = k;
    tools[k]->setChecked(true);
    if (tracks->current.property >= 0)
        tracks->current.property = k;
    refresh(true);
}
void Editor::pick(TrackId id, bool single) {
    if (single)
        selection = {id.node};
    tracks->selected = selection;
    view->selectedBones = selection;
    tracks->current = id;
    if (id.property >= 0) {
        tracks->expanded.insert(id.node);
        if (!findChannel(draft.clip, id)) {
            record();
            addChannel(draft.clip, id);
        }
        tool = id.property;
        tools[tool]->setChecked(true);
    }
    refresh(true);
}
QVector3D Editor::display(TrackId id) const {
    const auto &rest = original ? baseline[id.node] : scene->nodes[id.node].rest;
    const auto &p = pose[id.node];
    if (id.property == 0)
        return p.position - rest.position;
    if (id.property == 1)
        return (rest.rotation.inverted() * p.rotation).toEulerAngles();
    QVector3D scale = p.scale;
    for (int i = 0; i < 3; i++)
        if (rest.scale[i] != 0)
            scale[i] /= rest.scale[i];
    return scale;
}
void Editor::refresh(bool follow) {
    if (historyChanged && !timer.isActive())
        historyChanged();
    auto &clip = draft.clip;
    float t = tracks->seconds;
    if (original) {
        baseline = scene->sample(&*original, t);
        pose = correctedPose(*scene, *original, clip, t);
    } else
        pose = scene->sample(&clip, t);
    for (auto &[id, v] : draft.pending)
        setValue(pose[id.node], paths[id.property], v);
    scene->apply(pose);
    view->refreshMask();
    int n = tracks->current.node;
    if (n < 0)
        return;
    showNumber(length, clip.duration);
    showNumber(fps, 1.f / clip.frameStep);
    jointName->setText(nodeLabel(*scene, n));
    propertyName->setText(jointName->text() + "   ›   " + properties[tool]);
    position->setText(QString("Frame   %1 / %2      %3 s")
                          .arg(qRound(t / clip.frameStep))
                          .arg(qRound(clip.duration / clip.frameStep))
                          .arg(t, 0, 'f', 2));
    for (int k = 0; k < 3; k++) {
        auto v = display({n, k});
        for (int j = 0; j < 3; j++) {
            showNumber(fields[k][j], v[j]);
            if (k == tool)
                showNumber(values[j], v[j]);
        }
        auto *c = findChannel(clip, {n, k});
        bool on = c && keyAt(*c, t) >= 0;
        diamonds[k]->setText(on ? "◆" : "◇");
        diamonds[k]->setStyleSheet(on ? "color:#ffc560;" : "");
    }
    direct->setEnabled(limbTip(*scene, n));
    pole->setEnabled(direct->isEnabled() && !direct->isChecked());
    notice->setText(draft.pending.empty() ? "" : "Unkeyed pose · I inserts a key");
    if (follow)
        tracks->rebuild(true);
    else if (!timer.isActive())
        tracks->rebuild();
    else
        tracks->viewport()->update();
}
void Editor::record() {
    if (undo.size() >= 60)
        undo.erase(undo.begin());
    undo.push_back(draft);
    redo.clear();
}
void Editor::history(bool forward) {
    auto &from = forward ? redo : undo;
    auto &to = forward ? undo : redo;
    if (from.empty())
        return;
    setPlaying(false);
    to.push_back(std::move(draft));
    draft = std::move(from.back());
    from.pop_back();
    tracks->seconds = std::min(tracks->seconds, draft.clip.duration);
    tracks->keys.clear();
    refresh(true);
}
void Editor::addKey(TrackId id, QVector4D value) {
    auto &c = addChannel(draft.clip, id);
    if (original) {
        auto base = valueOf(baseline[id.node], c.path);
        if (c.time.empty()) {
            auto identity = correctionDelta(c.path, base, base);
            putKey(c, 0, identity);
            putKey(c, draft.clip.duration, identity);
        }
        value = correctionDelta(c.path, base, value);
    } else if (c.time.empty() && tracks->seconds > 1e-5f)
        putKey(c, 0, valueOf(scene->nodes[id.node].rest, c.path));
    putKey(c, tracks->seconds, value);
    tracks->expanded.insert(id.node);
    draft.pending.erase(id);
}
void Editor::commitPending() {
    auto changes = draft.pending;
    for (auto &[id, v] : changes)
        addKey(id, v);
}
void Editor::insert(TrackId id) {
    setPlaying(false);
    record();
    tracks->keys.clear();
    if (id.property >= 0)
        addKey(id, valueOf(pose[id.node], paths[id.property]));
    else if (!draft.pending.empty())
        commitPending();
    else
        for (int j : selection)
            for (int k = 0; k < 3; k++)
                addKey({j, k}, valueOf(pose[j], paths[k]));
    refresh(true);
}
bool Editor::settle() {
    if (draft.pending.empty())
        return true;
    QMessageBox prompt(QMessageBox::Question, "Unkeyed pose", "Keep the changed pose at this frame?",
                       QMessageBox::NoButton, this);
    auto *save = prompt.addButton("Key changes", QMessageBox::AcceptRole);
    auto *discard = prompt.addButton("Discard", QMessageBox::DestructiveRole);
    prompt.addButton("Stay", QMessageBox::RejectRole);
    prompt.exec();
    if (prompt.clickedButton() == save) {
        record();
        commitPending();
    } else if (prompt.clickedButton() == discard) {
        record();
        draft.pending.clear();
    } else
        return false;
    return true;
}
bool Editor::seek(float t) {
    setPlaying(false);
    if (std::abs(t - tracks->seconds) > 1e-6f && !settle())
        return false;
    tracks->seconds = std::clamp(t, 0.f, draft.clip.duration);
    refresh();
    return true;
}
void Editor::setPlaying(bool on) {
    if (on && !settle())
        return;
    if (on) {
        if (tracks->seconds >= draft.clip.duration)
            tracks->seconds = 0;
        elapsed.restart();
        timer.start();
    } else
        timer.stop();
    play->setText(on ? "Ⅱ" : "▶");
}
void Editor::editValue(int k, int j, double number) {
    setPlaying(false);
    int node = tracks->current.node;
    if (node < 0)
        return;
    record();
    auto v = display({node, k});
    v[j] = number;
    const auto &rest = original ? baseline[node] : scene->nodes[node].rest;
    QVector4D result;
    if (k == 0)
        result = QVector4D(rest.position + v, 0);
    if (k == 1)
        result = (rest.rotation * QQuaternion::fromEulerAngles(v)).normalized().toVector4D();
    if (k == 2)
        result = QVector4D(rest.scale * v, 0);
    draft.pending[{node, k}] = result;
    addChannel(draft.clip, {node, k});
    if (automatic->isChecked())
        addKey({node, k}, result);
    pick({node, k}, false);
}
void Editor::matchFirst() {
    if (!settle())
        return;
    record();
    if (original) {
        auto start = correctedPose(*scene, *original, draft.clip, 0);
        auto end = scene->sample(&*original, draft.clip.duration);
        for (int i : scene->order)
            for (int k = 0; k < 3; ++k) {
                auto a = valueOf(start[i], paths[k]), b = valueOf(end[i], paths[k]);
                if ((a - b).length() < 1e-6f && !findChannel(draft.clip, {i, k}))
                    continue;
                auto &c = addChannel(draft.clip, {i, k});
                if (c.time.empty())
                    putKey(c, 0, correctionDelta(c.path, a, a));
                putKey(c, draft.clip.duration, correctionDelta(c.path, b, a));
            }
    } else
        for (auto &c : draft.clip.channels)
            if (!c.time.empty())
                putKey(c, draft.clip.duration, c.sample(0));
    refresh();
}
void Editor::finish() {
    setPlaying(false);
    if (!settle())
        return;
    auto out = draft.clip;
    out.name = name->text().trimmed();
    ensureSpan(out);
    if (out.name.isEmpty() || used.contains(out.name, Qt::CaseInsensitive) || out.channels.empty()) {
        QMessageBox::information(this, "Create Clip",
                                 "Enter a unique clip name and insert at least one key.");
        return;
    }
    try {
        if (original)
            out = bakeCorrections(*scene, *original, out);
        create(out);
        accept();
    } catch (const std::exception &e) {
        QMessageBox::warning(this, "Create Clip", e.what());
    }
}
void Editor::addTrack() {
    QDialog d(this);
    d.setWindowTitle("Add Track");
    QFormLayout form(&d);
    QComboBox nodes, property;
    nodes.setEditable(true);
    nodes.setInsertPolicy(QComboBox::NoInsert);
    for (auto i : scene->order)
        nodes.addItem(nodeLabel(*scene, i) + QString("  [%1]").arg(i), i);
    nodes.setCurrentIndex(nodes.findData(tracks->current.node));
    nodes.completer()->setFilterMode(Qt::MatchContains);
    property.addItems(properties);
    property.setCurrentIndex(tool);
    form.addRow("Bone or object", &nodes);
    form.addRow("Property", &property);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() && nodes.currentIndex() >= 0)
        pick({nodes.currentData().toInt(), property.currentIndex()});
}
void Editor::keyCommand(QString cmd, float shift) {
    if (!settle())
        return;
    auto &clip = draft.clip;
    QList<StoredKey> batch;
    if (cmd == "Paste")
        batch = clipboard;
    else
        for (auto id : tracks->keys) {
            auto *c = findChannel(clip, id.track);
            if (!c)
                continue;
            int i = keyAt(*c, id.time);
            if (i < 0)
                continue;
            StoredKey key{id, c->sample(id.time), {}, {}, c->interpolation};
            if (c->interpolation == "CUBICSPLINE") {
                key.in = c->values[3 * i];
                key.out = c->values[3 * i + 2];
            }
            batch.append(key);
        }
    if (batch.empty())
        return;
    if (cmd == "Copy") {
        clipboard = batch;
        return;
    }
    float first = batch.front().id.time, last = first;
    for (auto &k : batch) {
        first = std::min(first, k.id.time);
        last = std::max(last, k.id.time);
    }
    if (cmd == "Paste")
        shift = tracks->seconds - first;
    if (cmd == "Duplicate")
        shift = last - first + clip.frameStep;
    if (first + shift < -.00001f || last + shift > clip.duration + .00001f) {
        notice->setText("The selection extends past the clip.");
        return;
    }
    Clip result = clip;
    if (cmd == "Delete" || cmd == "Move")
        for (auto &k : batch) {
            auto *c = findChannel(result, k.id.track);
            int i = keyAt(*c, k.id.time);
            if (i >= 0)
                eraseKey(*c, i);
        }
    std::set<KeyId> next;
    bool overwrite = false;
    if (cmd != "Delete")
        for (auto &k : batch) {
            float t = std::clamp(k.id.time + shift, 0.f, result.duration);
            auto &c = addChannel(result, k.id.track);
            if (c.time.empty())
                c.interpolation = k.mode;
            if (keyAt(c, t) >= 0 && !overwrite) {
                if (QMessageBox::question(this, "Replace keys",
                                          "Replace existing keys at the destination?") != QMessageBox::Yes)
                    return;
                overwrite = true;
            }
            putKey(c, t, k.value);
            if (c.interpolation == "CUBICSPLINE") {
                int i = keyAt(c, t);
                c.values[i * 3] = k.in;
                c.values[3 * i + 2] = k.out;
            }
            next.insert({k.id.track, t});
        }
    record();
    clip = std::move(result);
    tracks->keys = next;
    if (cmd == "Move")
        tracks->seconds = std::clamp(tracks->seconds + shift, 0.f, clip.duration);
    refresh();
}
MoveGizmo Editor::gizmo(View &v) const {
    auto &world = scene->nodes[tracks->current.node].world;
    auto basis = space->currentIndex() ? QQuaternion() : decompose(world).rotation;
    return MoveGizmo(v, origin(world), basis,
                     tool == 0   ? HandleShape::PlaneArrow
                     : tool == 1 ? HandleShape::Ring
                                 : HandleShape::Block);
}
bool Editor::eventOnView(View &v, QEvent *event) {
    if (tracks->current.node < 0)
        return false;
    if (event->type() == QEvent::KeyPress) {
        auto *e = static_cast<QKeyEvent *>(event);
        if (handle && e->key() == Qt::Key_Escape) {
            endDrag(true);
            return true;
        }
        if (e->key() == Qt::Key_F) {
            grid->frameAll(tracks->current.node);
            return true;
        }
        return false;
    }
    auto *e = static_cast<QMouseEvent *>(event);
    if (!handle && e->type() == QEvent::MouseButtonPress && e->button() == Qt::LeftButton &&
        !(e->modifiers() & Qt::AltModifier)) {
        auto g = gizmo(v);
        axis = g.hit(e->position());
        if (axis < 0)
            return false;
        setPlaying(false);
        v.setFocus();
        dragView = &v;
        press = e->position();
        handle = std::make_unique<MoveGizmo>(g);
        startPose = pose;
        beforeDrag = draft.pending;
        axes = space->currentIndex() ? QQuaternion()
                                     : decompose(scene->nodes[tracks->current.node].world).rotation;
        return true;
    }
    if (!handle || &v != dragView)
        return false;
    if (e->type() == QEvent::MouseMove)
        drag(e->position());
    if (e->type() == QEvent::MouseButtonRelease) {
        drag(e->position());
        endDrag(false);
    }
    return true;
}
void Editor::drag(QPointF pos) {
    auto delta = pos - press;
    draft.pending = beforeDrag;
    auto now = startPose;
    scene->apply(now);
    auto inverse = dragView->cameraMatrix().inverted();
    auto right = inverse.column(0).toVector3D().normalized(),
         up = inverse.column(1).toVector3D().normalized();
    QVector3D offset;
    QQuaternion rotation;
    QVector3D factor(1, 1, 1);
    if (tool == 0) {
        if (axis == 3)
            offset = (right * delta.x() - up * delta.y()) *
                     dragView->pixelScale(origin(scene->nodes[tracks->current.node].world));
        else if (axis < 3)
            offset[axis] = handle->displacement(axis, delta);
        else {
            int i = (axis - 4 + 1) % 3, j = (axis - 4 + 2) % 3;
            auto a = handle->tips[i] - handle->origin, b = handle->tips[j] - handle->origin;
            double det = a.x() * b.y() - a.y() * b.x();
            if (std::abs(det) > 1) {
                offset[i] = handle->unit * (delta.x() * b.y() - delta.y() * b.x()) / det;
                offset[j] = handle->unit * (delta.y() * a.x() - delta.x() * a.y()) / det;
            }
        }
        if (axis != 3)
            offset = axes.rotatedVector(offset);
    } else if (tool == 1) {
        if (axis == 3)
            rotation = QQuaternion::fromAxisAndAngle(
                QVector3D::crossProduct(right, up),
                QLineF(handle->origin, press).angleTo(QLineF(handle->origin, pos)));
        else {
            QVector3D unit;
            unit[axis] = 1;
            rotation = QQuaternion::fromAxisAndAngle(axes.rotatedVector(unit),
                                                     handle->rotationDegrees(axis, press, pos));
        }
    } else {
        auto f = std::clamp(handle->scaleFactor(axis >= 3 ? 3 : axis, delta), .001f, 1000.f);
        for (int i = 0; i < 3; i++)
            if (axis == i || axis == 3 || (axis >= 4 && axis - 4 != i))
                factor[i] = f;
    }
    float residual = 0;
    for (int n : selection) {
        bool inherited = false;
        for (int j = scene->nodes[n].parent; j >= 0; j = scene->nodes[j].parent)
            if (selection.contains(j))
                inherited = true;
        if (inherited)
            continue;
        auto parent = parentWorld(*scene, n);
        auto q = decompose(parent).rotation;
        if (tool == 0 && limbTip(*scene, n) && !direct->isChecked() && selection.size() == 1) {
            auto world = scene->nodes[n].world;
            residual = solveLimb(*scene, now, n, origin(world) + offset, decompose(world).rotation, 0,
                                 pole->value());
        } else if (tool == 0)
            now[n].position += parent.inverted().mapVector(offset);
        else if (tool == 1)
            now[n].rotation = (q.inverted() * rotation * q * now[n].rotation).normalized();
        else
            now[n].scale *= factor;
    }
    for (int n : scene->order)
        for (int k = 0; k < 3; k++) {
            auto value = valueOf(now[n], paths[k]);
            if ((value - valueOf(startPose[n], paths[k])).length() > 1e-6f)
                draft.pending[{n, k}] = value;
        }
    refresh();
    if (residual > .0001f)
        notice->setText("Target beyond reach · Move the shoulder or use Direct offset");
}
void Editor::endDrag(bool cancel) {
    handle.reset();
    dragView = nullptr;
    auto changed = draft.pending;
    draft.pending = beforeDrag;
    if (!cancel && changed != beforeDrag) {
        record();
        draft.pending = changed;
        if (automatic->isChecked())
            commitPending();
    }
    refresh(true);
}
void Editor::keyPressEvent(QKeyEvent *e) {
    if (waitingForInput())
        return QDialog::keyPressEvent(e);
    if (e->matches(QKeySequence::Undo))
        history(false);
    else if (e->matches(QKeySequence::Redo))
        history(true);
    else if (e->matches(QKeySequence::Copy))
        keyCommand("Copy");
    else if (e->matches(QKeySequence::Paste))
        keyCommand("Paste");
    else if (e->key() == Qt::Key_Delete)
        keyCommand("Delete");
    else if (e->key() == Qt::Key_D && e->modifiers() & Qt::ControlModifier)
        keyCommand("Duplicate");
    else if (e->key() == Qt::Key_I)
        insert(tracks->current);
    else if (e->key() == Qt::Key_Space)
        setPlaying(!timer.isActive());
    else if (e->key() == Qt::Key_F)
        grid->frameAll(tracks->current.node);
    else if (e->key() < 128 && QString("GRS").contains(QChar(e->key())))
        setTool(QString("GRS").indexOf(QChar(e->key())));
    else if (e->key() >= Qt::Key_X && e->key() <= Qt::Key_Z && handle)
        axis = e->key() - Qt::Key_X;
    else if (e->key() == Qt::Key_Escape && handle)
        endDrag(true);
    else
        QDialog::keyPressEvent(e);
}
