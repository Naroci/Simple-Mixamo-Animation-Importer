#include "transfer_dialog.h"
#include "icons.h"
#include "files.h"
#include <cmath>
namespace {
QPushButton *command(QHBoxLayout *bar, Icon icon, QString name, std::function<void()> fn,
                     bool toggle = false) {
    auto *b = new QPushButton(lineIcon(icon), name);
    b->setAutoDefault(false);
    b->setToolTip(name);
    b->setCheckable(toggle);
    bar->addWidget(b);
    QObject::connect(b, &QPushButton::clicked, b, std::move(fn));
    return b;
}
QHBoxLayout *line(QVBoxLayout *layout) {
    auto *row = new QHBoxLayout;
    layout->addLayout(row);
    return row;
}
QString fileName(QString path) { return QFileInfo(path).fileName(); }
QString textTime(float t) { return QString::number(t, 'f', 2); }
void caption(View &view, QPainter &p) {
    if (view.selectedBones.empty() || view.meshMask)
        return;
    for (auto &segment : view.projectedBones())
        if (view.selectedBones.contains(segment.joint)) {
            auto pt = segment.line.p1();
            if (!view.rect().contains(pt.toPoint()))
                return;
            p.setPen(QPen(QColor("#49e4ff"), 1.5));
            int w = p.fontMetrics().horizontalAdvance(view.accessibleName()) + 20;
            QRectF box(std::clamp(pt.x() - w - 28., 5., std::max(5., double(view.width() - w - 5))),
                       std::max(5., pt.y() - 60), w, 26);
            p.drawLine(pt, box.bottomRight());
            p.setBrush(QColor("#16222d"));
            p.drawRoundedRect(box, 4, 4);
            p.drawText(box, Qt::AlignCenter, view.accessibleName());
            return;
        }
}
} // namespace
TransferDialog::TransferDialog(QWidget *parent, QString model, std::shared_ptr<Scene> dst, QStringList names,
                               Loader loader)
    : WorkspacePage(parent, 2), load(std::move(loader)), path(model), folder(QFileInfo(model).absolutePath()),
      used(names), target(std::move(dst)) {
    setWindowTitle("Transfer Motion");
    setAcceptDrops(true);

    auto *layout = new QVBoxLayout(this);
    auto *bar = line(layout);
    auto *title = new QLabel("Transfer Motion");
    title->setStyleSheet("font-size:19px;font-weight:bold;");
    bar->addWidget(title);
    bar->addStretch();
    live = command(bar, Icon::Front, "Live Preview", [this] { preview(); }, true);
    live->setChecked(true);
    bones = command(bar, Icon::Skeleton, "Bones", [this] { preview(); }, true);
    bones->setChecked(true);
    original = command(bar, Icon::Mesh, "Show original", [] {});
    original->setToolTip("Hold to compare the unmodified target");
    connect(original, &QPushButton::pressed, this, [this] { preview(); });
    connect(original, &QPushButton::released, this, [this] { preview(); });
    profile = new QComboBox;
    profile->addItems({"Full body", "First-person arms", "Custom"});
    bar->addWidget(profile);
    connect(profile, &QComboBox::activated, this, [this](int i) {
        if (!map)
            return;
        map->arms = i == 1;
        if (i == 2) {
            map->match();
            for (auto &r : map->pairs)
                if (!r.locked)
                    r.target = -1;
        } else
            map->match();
        rows();
        evaluate();
    });
    command(bar, Icon::Open, "Load mapping…", [this] { mapping(false); });
    auto *heads = line(layout);
    command(heads, Icon::Open, "Source…", [this] {
        auto file = chooseFiles(this, "Open Motion Source", folder).value(0);
        if (!file.isEmpty())
            openSource(file);
    });
    sourceTitle = new QLabel(target ? "Drop a file with clips here" : "Source");
    heads->addWidget(sourceTitle, 1);
    targetTitle = new QLabel("Target   " + fileName(path));
    heads->addWidget(targetTitle, 1);
    preset = command(heads, Icon::Transfer, "P8 + reference", [this] {
        QDir dir(folder);
        dir.cdUp();
        attach(dir.filePath("p8/P8_Base_Weapon_w.glb"), dir.filePath("tests/Arns_PreEdited_1.glb"));
    });
    preset->hide();
    addParts = command(heads, Icon::Add, "Add Parts…", [this] {
        auto file = chooseFiles(this, "Open Rigid Parts", folder).value(0);
        if (!file.isEmpty())
            attach(file);
    });
    addParts->setEnabled(false);
    auto *views = new QHBoxLayout;
    layout->addLayout(views, 3);
    left = new View;
    right = new View;
    for (auto *v : {left, right}) {
        v->setMinimumSize(310, 190);
        views->addWidget(v);
        v->poseBones = true;
        v->editingMask = bool(target);
        v->meshMask = false;
        v->overlayDraw = caption;
        v->setToolTip("Click a bone or mesh · Alt-drag to orbit · F to focus");
    }
    left->picked = [this](QSet<int> hits, auto, bool) {
        if (!map || hits.isEmpty())
            return;
        for (int r = 0; r < int(map->pairs.size()); ++r)
            if (hits.contains(map->pairs[r].source)) {
                filter->clear();
                if (table->isRowHidden(r))
                    all->setChecked(true);
                hideRows();
                table->setCurrentCell(r, 1);
                return;
            }
    };
    right->picked = [this](QSet<int> hits, auto, bool) {
        if (map && !hits.empty() && map->destinations.contains(*hits.begin()))
            assign(table->currentRow(), *hits.begin());
    };
    if (target) {
        target->evaluate(-1, 0);
        right->setScene(target, true);
    }
    auto *transport = line(layout);
    play = command(
        transport, Icon::Clip, "Play",
        [this] {
            if (play->isChecked()) {
                elapsed.start();
                timer.start(16);
            } else
                timer.stop();
        },
        true);
    clips = new QComboBox;
    clips->setMinimumWidth(203);
    clips->setObjectName("sourceClips");
    transport->addWidget(clips);
    time = new QSlider(Qt::Horizontal);
    time->setRange(0, 10000);
    transport->addWidget(time, 1);
    clock = new QLabel("0.00 / 0.00 s");
    transport->addWidget(clock);
    connect(time, &QSlider::valueChanged, this, [this] { preview(); });
    connect(clips, &QComboBox::activated, this, [this] {
        time->setValue(0);
        evaluate();
    });
    connect(&timer, &QTimer::timeout, this, [this] {
        if (result.clip.duration > 0)
            time->setValue((time->value() + qRound(elapsed.restart() * 10. / result.clip.duration)) % 10000);
    });
    command(transport, Icon::Skeleton, "Set reference pose…", [this] { setReference(); });
    auto *options = line(layout);
    status = new QLabel("Bone & part mapping");
    options->addWidget(status, 1);
    issues = new QComboBox;
    issues->hide();
    options->addWidget(issues);
    connect(issues, &QComboBox::activated, this, [this](int k) {
        if (k > 0) {
            play->setChecked(false);
            timer.stop();
            time->setValue(issues->itemData(k).toInt());
        }
    });
    filter = new QLineEdit;
    filter->setPlaceholderText("Find bone or part");
    filter->setMaximumWidth(182);
    options->addWidget(filter);
    connect(filter, &QLineEdit::textChanged, this, [this] { hideRows(); });
    mirror = command(
        options, Icon::Rotate, "Mirror X",
        [this] {
            if (map) {
                map->mirror = mirror->isChecked();
                evaluate();
            }
        },
        true);
    all = command(options, Icon::Skeleton, "Show all bones", [this] { hideRows(); }, true);
    command(options, Icon::Transfer, "Auto Match", [this] {
        if (map) {
            map->match();
            rows();
            evaluate();
        }
    });
    table = new QTableWidget(0, 5);
    table->setObjectName("boneMapping");
    table->setStyleSheet("QTableWidget{selection-color:#ecf5ff;selection-background-color:#244a68;}");
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(38);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setHorizontalHeaderLabels({"Role", "Source", "Target", "Action", "Lock"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    connect(table, &QTableWidget::currentCellChanged, this, [this](int r) { select(r); });
    connect(table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (map && item->column() == 4)
            map->pairs[item->row()].locked = item->checkState() == Qt::Checked;
    });
    layout->addWidget(table, 2);
    auto *end = line(layout);
    command(end, Icon::Save, "Save mapping…", [this] { mapping(true); });
    reference = new QLabel("Reference   Rest pose");
    end->addWidget(reference, 1);
    auto *cancel = new QPushButton("Cancel");
    end->addWidget(cancel);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    proceed = command(end, Icon::Transfer, "Review Clips…", [this] { review(); });
    proceed->setStyleSheet("background:#236ac4");
    proceed->setEnabled(false);
    if (!target)
        waitForInput(cancel);
}
void TransferDialog::attempt(std::function<void()> fn) {
    try {
        fn();
    } catch (const std::exception &e) {
        QMessageBox::warning(this, "Transfer Motion", e.what());
    }
}
void TransferDialog::dragEnterEvent(QDragEnterEvent *e) {
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}
void TransferDialog::dropEvent(QDropEvent *e) {
    auto file = e->mimeData()->urls().value(0).toLocalFile();
    if (!file.isEmpty()) {
        e->acceptProposedAction();
        openSource(file);
    }
}
void TransferDialog::openSource(QString file) {
    if (!target)
        return;
    attempt([&] {
        auto next = load(file, false);
        if (next->clips.empty())
            throw std::runtime_error("Choose a source with animation clips.");
        source = next;
        left->setScene(source, true);
        sourceTitle->setText(fileName(file) + QString("   ·   %1 bones   ·   %2 clips")
                                                  .arg(jointsOf(*source).size())
                                                  .arg(source->clips.size()));
        clips->clear();
        for (auto &c : source->clips)
            clips->addItem(c.name);
        setup();
    });
}
void TransferDialog::attach(QString file, QString ref) {
    attempt([&] {
        auto prepared = ref.isEmpty() ? nullptr : load(ref, false);
        auto next = load(file, true);
        target = next;
        partPath = file;
        if (prepared) {
            calibration = prepared;
            refPath = ref;
            refClip = prepared->clips.empty() ? -1 : 0;
            refTime = 0;
        }
        right->setScene(target, true);
        setup();
    });
}
void TransferDialog::setup() {
    QSignalBlocker stopTime(time);
    map = std::make_unique<Transfer>(*source, *target);
    play->setChecked(false);
    timer.stop();
    profile->setCurrentIndex(map->arms ? 1 : 0);
    mirror->setChecked(map->mirror);
    all->setChecked(!map->usp);
    filter->clear();
    clips->setCurrentIndex(std::max(0, map->sourceClip));
    time->setValue(0);
    targetTitle->setText(
        "Target   " + fileName(path) + (partPath.isEmpty() ? "" : " + " + fileName(partPath)) +
        QString("   ·   %1 bones   ·   %2 parts").arg(jointsOf(*target).size()).arg(map->parts.size()));
    QDir dir(folder);
    dir.cdUp();
    preset->setVisible(map->usp && map->parts.empty() && dir.exists("p8/P8_Base_Weapon_w.glb") &&
                       dir.exists("tests/Arns_PreEdited_1.glb"));
    addParts->setEnabled(true);
    addParts->setText(partPath.isEmpty() ? "Add Parts…" : "Replace Parts…");
    reference->setProperty("stored", false);
    reference->setText("Reference   Rest pose");
    if (!calibration) {
        refClip = -1;
        refTime = 0;
    }
    if (calibration) {
        map->calibrate(calibration.get(), refClip, refTime);
        reference->setText("Reference   " + fileName(refPath) +
                           (refClip < 0 ? "" : "  /  " + calibration->clips[refClip].name) + "  /  " +
                           textTime(refTime) + " s");
    }
    rows();
    evaluate(true);
}
void TransferDialog::rows() {
    QSignalBlocker block(table);
    int current = table->currentRow();
    table->clearContents();
    table->setRowCount(map->pairs.size());
    for (int r = 0; r < table->rowCount(); ++r) {
        auto &p = map->pairs[r];
        table->setItem(r, 0, new QTableWidgetItem(p.role));
        table->setItem(r, 1, new QTableWidgetItem(nodeLabel(*source, p.source)));
        auto *combo = new QComboBox;
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setEditable(true);
        combo->setInsertPolicy(QComboBox::NoInsert);
        combo->addItem("Skip", -1);
        for (int j : target->order)
            if (map->destinations.contains(j))
                combo->addItem(nodeLabel(*target, j) + QString("  [%1]").arg(j), j);
        combo->completer()->setFilterMode(Qt::MatchContains);
        combo->setCurrentIndex(combo->findData(p.target));
        table->setCellWidget(r, 2, combo);
        connect(combo, &QComboBox::activated, this,
                [this, r, combo] { assign(r, combo->currentData().toInt()); });
        connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [this, r, combo] {
            if (map && r < int(map->pairs.size()))
                combo->setEditText(combo->itemText(combo->findData(map->pairs[r].target)));
        });
        table->setItem(r, 3,
                       new QTableWidgetItem(p.target < 0              ? "Skip"
                                            : p.role.endsWith("hand") ? "Review hand role"
                                            : p.role == "Slide"       ? "Fit travel"
                                            : p.role == "Magazine"    ? "Separate motion"
                                                                      : "Use reference offset"));
        auto *lock = new QTableWidgetItem;
        lock->setCheckState(p.locked ? Qt::Checked : Qt::Unchecked);
        table->setItem(r, 4, lock);
    }
    hideRows();
    int row = std::clamp(current, 0, std::max(0, table->rowCount() - 1));
    table->setCurrentCell(row, 1);
    select(row);
}
void TransferDialog::hideRows() {
    if (!map)
        return;
    auto query = filter->text().trimmed();
    for (int r = 0; r < table->rowCount() && r < int(map->pairs.size()); ++r) {
        auto &p = map->pairs[r];
        auto text = p.role + " " + nodeLabel(*source, p.source) +
                    (p.target < 0 ? "" : " " + nodeLabel(*target, p.target));
        table->setRowHidden(r, query.isEmpty() ? (!all->isChecked() && map->usp && map->arms &&
                                                  (p.role == "Finger" || p.role == "Bone"))
                                               : !text.contains(query, Qt::CaseInsensitive));
    }
}
void TransferDialog::select(int r) {
    if (!map || r < 0 || r >= int(map->pairs.size()))
        return;
    auto &p = map->pairs[r];
    left->selectedBones = {p.source};
    left->setAccessibleName(nodeLabel(*source, p.source));
    right->selectedBones.clear();
    if (p.target >= 0) {
        right->selectedBones.insert(p.target);
        right->setAccessibleName(nodeLabel(*target, p.target));
    }
    left->refreshMask();
    right->refreshMask();
}
void TransferDialog::assign(int r, int node) {
    if (!map || r < 0 || r >= int(map->pairs.size()))
        return;
    auto *combo = static_cast<QComboBox *>(table->cellWidget(r, 2));
    auto &p = map->pairs[r];
    if (node >= 0)
        for (auto &other : map->pairs)
            if (other.target == node && other.source != p.source) {
                combo->setCurrentIndex(combo->findData(p.target));
                status->setText("Already assigned to " + nodeLabel(*source, other.source) +
                                ". Select Skip there first.");
                return;
            }
    p.target = node;
    p.locked = true;
    combo->setCurrentIndex(combo->findData(node));
    table->item(r, 3)->setText(node < 0 ? "Skip" : "Manual match");
    table->item(r, 4)->setCheckState(Qt::Checked);
    table->setCurrentCell(r, 1);
    select(r);
    evaluate();
}
void TransferDialog::evaluate(bool frame) {
    if (!map)
        return;
    result = {};
    proceed->setEnabled(false);
    attempt([&] {
        result = map->bake(clips->currentIndex());
        issues->clear();
        issues->addItem(QString("%1 reach warnings").arg(result.issues.size()));
        for (auto &i : result.issues)
            issues->addItem(QString("%1 – %2 s · %3 units")
                                .arg(textTime(i.begin), textTime(i.end), QString::number(i.peak, 'g', 3)),
                            qRound(10000 * i.time / std::max(.0001f, result.clip.duration)));
        issues->setVisible(!result.issues.empty());
        int count = 0;
        for (auto &pair : map->pairs)
            if (pair.target >= 0)
                count++;
        status->setText(QString("%1 mapped   ·   %2 skipped").arg(count).arg(map->pairs.size() - count) +
                        (map->usp && map->arms ? "   ·   Review hand roles" : ""));
        proceed->setEnabled(count > 0);
        preview();
        if (frame) {
            if (map->arms) {
                left->frameArms();
                right->frameArms();
            } else {
                left->frame();
                right->frame();
            }
        }
    });
}
void TransferDialog::preview() {
    if (!source || !map)
        return;
    float t = result.clip.duration * time->value() / 10000.f;
    clock->setText(textTime(t) + " / " + textTime(result.clip.duration) + " s");
    left->meshMask = right->meshMask = !bones->isChecked();
    left->setPose(clips->currentIndex(), t);
    if (original->isDown() || !live->isChecked())
        right->setPose(-1, 0);
    else
        right->setPreview(result.clip, t);
}
void TransferDialog::setReference() {
    if (!map)
        return;
    timer.stop();
    play->setChecked(false);
    QDialog d(this);
    d.setWindowTitle("Set reference pose");
    QFormLayout form(&d);
    QComboBox hold, pose, receiver;
    auto fill = [](QComboBox &box, Scene &s, int current) {
        box.clear();
        box.addItem("Rest pose", -1);
        for (int i = 0; i < int(s.clips.size()); ++i)
            box.addItem(s.clips[i].name, i);
        box.setCurrentIndex(current + 1);
    };
    auto spin = [](QDoubleSpinBox &f, double n, double lo = 0, double hi = 1e6) {
        f.setRange(lo, hi);
        f.setDecimals(5);
        f.setValue(n);
        f.setSingleStep(.05);
    };
    QDoubleSpinBox a, b, scale, shoulder;
    fill(hold, *source, map->sourceClip);
    spin(a, map->sourceTime);
    spin(b, refTime);
    spin(scale, map->scale, .00001);
    spin(shoulder, map->shoulder, 0, 1);
    form.addRow("Source hold", &hold);
    form.addRow("Source time (s)", &a);
    auto prepared = calibration;
    auto file = refPath;
    bool keepStored = reference->property("stored").toBool();
    QPushButton choose("Open reference…"), reset("Use target");
    QLabel info(file.isEmpty() ? fileName(path) : fileName(file));
    form.addRow(&info);
    form.addRow(&choose, &reset);
    fill(pose, prepared ? *prepared : *target, refClip);
    if (keepStored) {
        pose.addItem("Saved calibration", -2);
        pose.setCurrentIndex(pose.count() - 1);
    }
    connect(&choose, &QPushButton::clicked, &d, [&] {
        auto p = chooseFiles(&d, "Open Reference", folder).value(0);
        if (!p.isEmpty())
            attempt([&] {
                prepared = load(p, false);
                file = p;
                info.setText(fileName(p));
                fill(pose, *prepared, prepared->clips.empty() ? -1 : 0);
                b.setValue(0);
            });
    });
    connect(&reset, &QPushButton::clicked, &d, [&] {
        file.clear();
        prepared.reset();
        info.setText(fileName(path));
        fill(pose, *target, -1);
        b.setValue(0);
    });
    form.addRow("Target pose", &pose);
    form.addRow("Target time (s)", &b);
    form.addRow("Motion scale", &scale);
    form.addRow("Shoulder travel (arm lengths)", &shoulder);
    for (int j : target->order)
        if (map->destinations.contains(j))
            receiver.addItem(nodeLabel(*target, j) + QString("  [%1]").arg(j), j);
    if (!right->selectedBones.empty())
        receiver.setCurrentIndex(receiver.findData(*right->selectedBones.begin()));
    form.addRow("Adjust local offset", &receiver);
    QDoubleSpinBox fields[9];
    auto edits = map->offsets;
    auto show = [&] {
        Pose p = edits.value(receiver.currentData().toInt());
        auto angles = p.rotation.toEulerAngles();
        for (int i = 0; i < 9; i++) {
            QSignalBlocker blocked(fields + i);
            fields[i].setValue(i < 3 ? p.position[i] : i < 6 ? angles[i - 3] : p.scale[i - 6]);
        }
    };
    for (int k = 0; k < 3; k++) {
        auto *row = new QHBoxLayout;
        for (int j = 0; j < 3; j++) {
            auto *f = fields + k * 3 + j;
            spin(*f, 0, k == 2 ? .00001 : -1e6);
            f->setPrefix(QString("XYZ").mid(j, 1) + " ");
            row->addWidget(f);
            connect(f, &QDoubleSpinBox::valueChanged, &d, [&] {
                Pose &p = edits[receiver.currentData().toInt()];
                QVector3D angles;
                for (int i = 0; i < 3; i++) {
                    p.position[i] = fields[i].value();
                    angles[i] = fields[i + 3].value();
                    p.scale[i] = fields[i + 6].value();
                }
                p.rotation = QQuaternion::fromEulerAngles(angles);
            });
        }
        form.addRow(k == 0 ? "Position" : k == 1 ? "Rotation (°)" : "Scale", row);
    }
    show();
    connect(&receiver, &QComboBox::activated, &d, show);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    if (!d.exec())
        return;
    attempt([&] {
        int chosen = pose.currentData().toInt();
        auto &s = prepared ? *prepared : *target;
        auto t = chosen < 0 ? 0 : std::min(float(b.value()), s.clips.at(chosen).duration);
        auto old = map->reference;
        try {
            if (chosen != -2)
                map->calibrate(&s, chosen, t);
        } catch (...) {
            map->reference = old;
            preview();
            throw;
        }
        calibration = prepared;
        refPath = file;
        refTime = t;
        refClip = std::max(-1, chosen);
        reference->setProperty("stored", chosen == -2);
        map->sourceClip = hold.currentData().toInt();
        map->sourceTime =
            map->sourceClip < 0 ? 0 : std::min(float(a.value()), source->clips.at(map->sourceClip).duration);
        map->offsets = edits;
        map->scale = scale.value();
        map->shoulder = shoulder.value();
        reference->setText("Reference   " + info.text() + "  /  " + pose.currentText() + "  /  " +
                           textTime(t) + " s");
        evaluate();
    });
}
void TransferDialog::mapping(bool save) {
    if (!map)
        return;
    attempt([&] {
        if (save) {
            QFileDialog d(this, "Save mapping", folder, "Motion mappings (*.json)");
            d.setOption(QFileDialog::DontUseNativeDialog);
            d.setAcceptMode(QFileDialog::AcceptSave);
            d.setDefaultSuffix("json");
            if (!runPicker(d))
                return;
            QSaveFile file(d.selectedFiles().first());
            auto data = QJsonDocument(map->save()).toJson();
            if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
                throw std::runtime_error("Could not write the mapping.");
        } else {
            auto file = chooseFiles(this, "Load mapping", folder, false, "Motion mappings (*.json)").value(0);
            if (file.isEmpty())
                return;
            QFile f(file);
            if (!f.open(QIODevice::ReadOnly) ||
                !map->restore(QJsonDocument::fromJson(f.readAll()).object())) {
                preview();
                throw std::runtime_error(
                    "Invalid mapping. Check both skeletons, the source hold and the attached parts.");
            }
            calibration.reset();
            refPath.clear();
            refClip = -1;
            refTime = 0;
            reference->setProperty("stored", true);
            reference->setText("Reference   " + fileName(file));
            profile->setCurrentIndex(map->arms ? 1 : 0);
            mirror->setChecked(map->mirror);
            rows();
            evaluate();
        }
    });
}
void TransferDialog::review() {
    if (!map)
        return;
    play->setChecked(false);
    timer.stop();
    QDialog d(this);
    d.setWindowTitle("Review Clips");
    d.resize(640, 570);
    QVBoxLayout layout(&d);
    QCheckBox confirm;
    if (map->usp && map->arms) {
        QStringList roles;
        for (auto &p : map->pairs)
            if (p.role.endsWith("hand"))
                roles << nodeLabel(*source, p.source) + " → " +
                             (p.target < 0 ? "Skip" : nodeLabel(*target, p.target));
        confirm.setText("Confirm hand roles   ·   " + roles.join("   ·   "));
        layout.addWidget(&confirm);
    } else
        confirm.setChecked(true);
    QTableWidget list(source->clips.size(), 2);
    list.setHorizontalHeaderLabels({"Source", "New clip name"});
    list.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    layout.addWidget(&list);
    QStringList priority = {"Idle_Unsil", "Shoot.1_Unsil", "Draw_Unsil", "Reload_Unsil"};
    std::vector<int> order;
    for (auto &n : priority)
        for (int i = 0; i < clips->count(); i++)
            if (clips->itemText(i) == n)
                order.push_back(i);
    for (int i = 0; i < clips->count(); i++)
        if (!priority.contains(clips->itemText(i)))
            order.push_back(i);
    auto names = used;
    for (int r = 0; r < list.rowCount(); r++) {
        auto n = clips->itemText(order[r]);
        auto *item = new QTableWidgetItem(n);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        item->setCheckState((map->usp ? priority.contains(n) : order[r] == clips->currentIndex())
                                ? Qt::Checked
                                : Qt::Unchecked);
        list.setItem(r, 0, item);
        auto next = n;
        int suffix = 2;
        while (names.contains(next, Qt::CaseInsensitive))
            next = n + QString(" (%1)").arg(suffix++);
        names << next;
        list.setItem(r, 1, new QTableWidgetItem(next));
    }
    QDialogButtonBox buttons(QDialogButtonBox::Cancel);
    auto *apply = buttons.addButton("Create Clips", QDialogButtonBox::AcceptRole);
    apply->setEnabled(confirm.isChecked());
    connect(&confirm, &QCheckBox::toggled, apply, &QPushButton::setEnabled);
    layout.addWidget(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &d, [&] {
        attempt([&] {
            QStringList names = used;
            std::vector<Clip> output;
            for (int r = 0; r < list.rowCount(); r++)
                if (list.item(r, 0)->checkState() == Qt::Checked) {
                    auto name = list.item(r, 1)->text().trimmed();
                    if (name.isEmpty() || names.contains(name, Qt::CaseInsensitive))
                        throw std::runtime_error("Use a unique, nonempty name for each clip.");
                    names << name;
                    auto clip = map->bake(order[r]).clip;
                    clip.name = name;
                    output.push_back(std::move(clip));
                }
            if (output.empty())
                throw std::runtime_error("Select at least one clip.");
            preview();
            create(output);
            d.accept();
        });
    });
    if (d.exec())
        accept();
    else
        preview();
}
