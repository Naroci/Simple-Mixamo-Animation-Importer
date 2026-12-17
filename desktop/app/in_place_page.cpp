#include "in_place_page.h"
#include "in_place.h"
#include "icons.h"
#include "timeline.h"
#include "pose.h"
#include <cmath>
InPlacePage::InPlacePage(QWidget *parent, std::shared_ptr<Scene> model, QList<QPair<int, QString>> clips,
                         int current)
    : WorkspacePage(parent, 3), scene(std::move(model)) {
    setObjectName("inPlacePage");
    auto *layout = new QGridLayout(this);
    grid = new ViewGrid;
    layout->addWidget(grid, 0, 0);
    layout->setColumnStretch(0, 1);
    auto *panel = new QFrame;
    panel->setObjectName("panel");
    panel->setFixedWidth(320);
    auto *side = new QVBoxLayout(panel);
    side->setContentsMargins(14, 10, 14, 10);
    side->setSpacing(6);
    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setFixedWidth(338);
    scroll->setWidget(panel);
    auto *rightColumn = new QVBoxLayout;
    layout->addLayout(rightColumn, 0, 1);
    rightColumn->addWidget(scroll, 1);
    auto label = [&](QString text, bool title = false) {
        auto *f = new QLabel(text);
        f->setWordWrap(true);
        f->setStyleSheet(title ? "background:transparent;font-size:20px;font-weight:bold"
                               : "background:transparent;color:#c9d3e1;font-size:14px");
        side->addWidget(f);
        return f;
    };
    auto combo = [&](QString title) {
        label(title);
        auto *box = new QComboBox;
        box->setAccessibleName(title);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        side->addWidget(box);
        return box;
    };
    label("In Place", true);
    sources = combo("Source clip");
    anchors = combo("Motion source");
    mode = combo("Mode");
    for (auto [index, text] : clips) {
        sources->addItem(text, index);
        used << text;
    }
    sources->setCurrentIndex(sources->findData(current));
    mode->addItems({"Lock position", "Remove travel"});
    mode->setToolTip("Lock to the starting position or remove start-to-end travel while retaining sway.");
    label("Lock world axes");
    auto *row = new QHBoxLayout;
    side->addLayout(row);
    for (int i = 0; i < 3; i++) {
        auto *b = axes[i] = new QPushButton(QStringList{"X", "Y · Height", "Z"}[i]);
        b->setCheckable(true);
        b->setChecked(i != 1);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this] { calculate(); });
    }
    hint = label("");
    compare = new QPushButton(lineIcon(Icon::Front), "  Hold to compare");
    side->addWidget(compare);
    connect(compare, &QPushButton::pressed, this, [this] { seek(timeline->seconds); });
    connect(compare, &QPushButton::released, this, [this] { seek(timeline->seconds); });
    side->addStretch();
    label("Clip name");
    name = new QLineEdit;
    name->setAccessibleName("Clip name");
    side->addWidget(name);
    auto *end = new QHBoxLayout;
    end->setContentsMargins(12, 0, 22, 4);
    rightColumn->addLayout(end);
    auto *cancel = new QPushButton("Cancel");
    end->addWidget(cancel);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    publish = new QPushButton("Create Clip");
    publish->setStyleSheet("background:#2377c9;font-weight:bold;");
    end->addWidget(publish, 2);
    auto *transport = new QHBoxLayout;
    layout->addLayout(transport, 1, 0, 1, 2);
    auto button = [&](QString text, QString tip, auto fn) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        transport->addWidget(b);
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };
    button("|◀", "Start of clip", [this] { seek(0); });
    button("◀", "Previous frame", [this] { seek(timeline->seconds - draft.frameStep); });
    play = button("▶", "Play or pause", [this](bool on) {
        if (on) {
            if (timeline->seconds >= draft.duration)
                seek(0);
            elapsed.start();
            timer.start(16);
        } else
            timer.stop();
        play->setText(on ? "Ⅱ" : "▶");
    });
    play->setCheckable(true);
    play->setShortcut(Qt::Key_Space);
    button("▶|", "Next frame", [this] { seek(timeline->seconds + draft.frameStep); });
    loop = button("Loop", "Loop", [] {});
    loop->setCheckable(true);
    loop->setChecked(true);
    transport->addStretch();
    clock = new QLabel;
    transport->addWidget(clock);
    timeline = new Timeline;
    layout->addWidget(timeline, 2, 0, 1, 2);
    timeline->seek = [this](double t) { seek(t); };
    connect(name, &QLineEdit::textChanged, this, [this] {
        timeline->name = name->text();
        timeline->update();
    });
    connect(&timer, &QTimer::timeout, this, [this] {
        double t = timeline->seconds + elapsed.restart() * .001;
        if (t >= draft.duration) {
            if (loop->isChecked() && draft.duration > 0)
                t = std::fmod(t, draft.duration);
            else
                play->click();
        }
        seek(t);
    });
    for (auto *b : findChildren<QPushButton *>())
        b->setAutoDefault(false);
    if (!scene || sources->currentIndex() < 0) {
        waitForInput(cancel);
        timeline->setEnabled(false);
        clock->setText("0.00 s / 0.00 s");
        hint->setText(scene ? "Use Add Animations to import a source clip."
                            : "Open a model with an animation or add a clip.");
        if (scene)
            grid->main->setScene(scene, true);
        return;
    }
    connect(sources, &QComboBox::currentIndexChanged, this, [this] { resetSource(); });
    for (auto *box : {anchors, mode})
        connect(box, &QComboBox::currentIndexChanged, this, [this] { calculate(); });
    connect(publish, &QPushButton::clicked, this, [this] {
        draft.name = name->text().trimmed();
        if (draft.name.isEmpty() || used.contains(draft.name, Qt::CaseInsensitive)) {
            QMessageBox::information(this, "In Place", "Enter a unique clip name.");
            return;
        }
        if (timer.isActive())
            play->click();
        try {
            create(draft);
            accept();
        } catch (const std::exception &e) {
            QMessageBox::warning(this, "In Place", e.what());
        }
    });
    hips = scene->hips;
    // Keep the camera fixed so the comparison shows actual world travel.
    scene->hips = -1;
    grid->main->setScene(scene, true);
    new QShortcut(QKeySequence("F"), this, [this] { grid->frameAll(); });
    resetSource();
}
void InPlacePage::resetSource() {
    const auto &clip = scene->clips.at(sources->currentData().toInt());
    QSignalBlocker blocker(anchors);
    anchors->clear();
    int anchor = hips >= 0 ? hips : motionAnchor(*scene, clip);
    anchors->addItem("Auto · " + nodeLabel(*scene, anchor), anchor);
    for (int i : scene->order)
        anchors->addItem(nodeLabel(*scene, i) + QString("  [%1]").arg(i), i);
    auto base = sources->currentText() + " In Place", next = base;
    for (int k = 2; used.contains(next, Qt::CaseInsensitive); ++k)
        next = base + QString(" (%1)").arg(k);
    name->setText(next);
    timeline->seconds = 0;
    calculate();
    grid->frameAll();
}
void InPlacePage::calculate() {
    const auto &source = scene->clips.at(sources->currentData().toInt());
    QVector3D mask;
    for (int k = 0; k < 3; k++)
        mask[k] = axes[k]->isChecked();
    try {
        draft = inPlace(*scene, source, anchors->currentData().toInt(), FixMode(mode->currentIndex()), mask);
        publish->setEnabled(true);
        hint->setText(!mask.y()              ? "Jump height and vertical bounce are preserved."
                      : mode->currentIndex() ? "Vertical travel is removed."
                                             : "Height stays at the starting position.");
    } catch (const std::exception &e) {
        draft = source;
        publish->setEnabled(false);
        hint->setText(e.what());
    }
    timeline->duration = draft.duration;
    seek(timeline->seconds);
}
void InPlacePage::seek(double seconds) {
    timeline->seconds = std::clamp(seconds, 0., double(draft.duration));
    timeline->update();
    if (compare->isDown())
        grid->main->setPose(sources->currentData().toInt(), timeline->seconds);
    else
        grid->main->setPreview(draft, timeline->seconds);
    clock->setText(QString("%1 s / %2 s").arg(timeline->seconds, 0, 'f', 2).arg(draft.duration, 0, 'f', 2));
}
