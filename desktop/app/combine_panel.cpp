#include "combine_panel.h"
#include <QtWidgets>

namespace {
enum Roles { ClipId = Qt::UserRole, Bones, Children };
QSet<int> joints(const QListWidgetItem *item) {
    return item ? item->data(Bones).value<QSet<int>>() : QSet<int>();
}
class MotionDelegate : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &i) const override {
        return i.data(Qt::SizeHintRole).toSize();
    }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        bool active = o.state & QStyle::State_Selected;
        QRect r = o.rect.adjusted(1, 2, -2, -2);
        r.setHeight(39);
        p->setPen(QPen(QColor(active ? "#409aff" : "#484e59"), active ? 2 : 1));
        p->setBrush(QColor("#262a32"));
        p->drawRoundedRect(r, 5, 5);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor("#a3b2c4"));
        for (int x : {8, 12})
            for (int y : {-4, 0, 4})
                p->drawEllipse(QPointF(r.left() + x, r.center().y() + y), 1.2, 1.2);
        QRect badge(r.right() - 104, r.top() + 6, 76, r.height() - 12);
        p->setBrush(QColor(active ? "#285e96" : "#414851"));
        p->drawRoundedRect(badge, 12, 12);
        p->setPen(QColor("#eef4fc"));
        auto n = i.data(Bones).value<QSet<int>>().size();
        p->drawText(badge, Qt::AlignCenter, QString("%1 %2").arg(n).arg(n == 1 ? "bone" : "bones"));
        QRect label = r.adjusted(21, 0, -111, 0);
        p->drawText(label, Qt::AlignVCenter,
                    p->fontMetrics().elidedText(i.data().toString(), Qt::ElideRight, label.width()));
        p->drawText(QRect(r.right() - 25, r.top(), 25, r.height()), Qt::AlignCenter, "×");
        p->restore();
    }
};
class MotionList : public QListWidget {
  public:
    std::function<void(int)> remove;
    QCheckBox *childOption = nullptr;
    void positionOption() {
        if (!childOption)
            return;
        childOption->setVisible(currentItem() != nullptr);
        if (currentItem()) {
            auto r = visualItemRect(currentItem());
            childOption->setGeometry(r.x() + 12, r.y() + 43, r.width() - 24, 25);
            childOption->raise();
        }
    }
    void updateGeometries() override {
        QListWidget::updateGeometries();
        positionOption();
    }
    void scrollContentsBy(int x, int y) override {
        QListWidget::scrollContentsBy(x, y);
        positionOption();
    }

  protected:
    void mousePressEvent(QMouseEvent *e) override {
        auto *item = itemAt(e->position().toPoint());
        if (item && e->button() == Qt::LeftButton && e->position().x() > visualItemRect(item).right() - 26) {
            remove(row(item));
            return;
        }
        QListWidget::mousePressEvent(e);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Delete && currentRow() >= 0) {
            remove(currentRow());
            return;
        }
        QListWidget::keyPressEvent(e);
    }
};
} // namespace

CombinePanel::CombinePanel(QWidget *parent) : QFrame(parent) {
    setObjectName("panel");
    setStyleSheet("QLabel,QCheckBox{background:transparent;}");
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(8);
    auto *title = new QLabel("Combine Clips");
    title->setStyleSheet("font-size:15pt;font-weight:bold;");
    layout->addWidget(title);
    layout->addWidget(new QLabel("Base motion"));
    base = new QComboBox;
    base->setAccessibleName("Base motion");
    layout->addWidget(base);
    layout->addWidget(new QLabel("Motions"));
    auto *rows = new MotionList;
    motions = rows;
    rows->setObjectName("motionRows");
    rows->setAccessibleName("Motion layers");
    rows->setItemDelegate(new MotionDelegate(rows));
    rows->setDragDropMode(QAbstractItemView::InternalMove);
    rows->setDefaultDropAction(Qt::MoveAction);
    rows->setToolTip("Drag rows to reorder. Lower rows take priority on shared bones.");
    rows->remove = [this](int row) { removeMotion(row); };
    layout->addWidget(rows, 1);
    children = new QCheckBox("Include child bones", rows->viewport());
    rows->childOption = children;
    children->setToolTip("Include all descendant bones in each new selection gesture.");
    children->setStyleSheet("QCheckBox::indicator{width:13px;height:13px;border:1px solid "
                            "#8090a5;border-radius:2px;background:#22272e;}"
                            "QCheckBox::indicator:checked{background:#2083db;border:2px solid #9dc8f8;}");
    auto *add = new QPushButton("＋  Add Motion");
    add->setAccessibleName("Add motion");
    layout->addWidget(add);
    hint = new QLabel("Draw around the area to select its bones.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#aebcca;font-style:italic;");
    layout->addWidget(hint);
    layout->addWidget(new QLabel("Clip name"));
    name = new QLineEdit;
    name->setAccessibleName("Combined clip name");
    name->setObjectName("combinedClipName");
    layout->addWidget(name);
    layout->addStretch(1);
    auto *buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    auto *back = new QPushButton("Cancel");
    buttons->addWidget(back);
    back->setAccessibleName("Cancel combination");
    createButton = new QPushButton("Create Clip");
    buttons->addWidget(createButton, 1);
    createButton->setStyleSheet("QPushButton:enabled {background:#1672cf;color:white;}");
    connect(back, &QPushButton::clicked, this, [this] {
        if (cancel)
            cancel();
    });
    connect(createButton, &QPushButton::clicked, this, [this] {
        if (create)
            create();
    });
    connect(add, &QPushButton::clicked, this, [this, add] {
        QMenu menu(this);
        for (const auto &[id, label] : available)
            menu.addAction(label, [this, id, label] { addMotion(id, label); });
        menu.exec(add->mapToGlobal(QPoint(0, add->height())));
    });
    connect(base, &QComboBox::currentIndexChanged, this, [this] {
        updateDefaultName();
        if (changed)
            changed();
    });
    connect(rows, &QListWidget::currentRowChanged, this, [this] {
        refreshRows();
        if (activeChanged)
            activeChanged();
    });
    connect(rows->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        refreshRows();
        updateDefaultName();
        if (changed)
            changed();
    });
    connect(children, &QCheckBox::toggled, this, [this](bool on) {
        if (auto *i = motions->currentItem())
            i->setData(Children, on);
    });
    connect(name, &QLineEdit::textEdited, this, [this] {
        customName = true;
        updateCreate();
        if (renamed)
            renamed();
    });
}
void CombinePanel::begin(const QList<std::pair<int, QString>> &clips, int initial) {
    QSignalBlocker b(base), m(motions);
    available = clips;
    motions->clear();
    base->clear();
    customName = false;
    for (auto &[id, label] : clips)
        base->addItem(label, id);
    base->setCurrentIndex(std::max(0, base->findData(initial)));
    refreshRows();
    updateDefaultName();
}
void CombinePanel::setHint(const QString &text) { hint->setText(text); }
int CombinePanel::baseClip() const { return base->currentData().toInt(); }
QString CombinePanel::clipName() const { return name->text().trimmed(); }
bool CombinePanel::hasActiveLayer() const { return motions->currentItem(); }
QSet<int> CombinePanel::activeBones() const { return joints(motions->currentItem()); }
bool CombinePanel::includeChildren() const { return children->isChecked(); }
std::vector<MotionLayer> CombinePanel::layers() const {
    std::vector<MotionLayer> result;
    for (int r = 0; r < motions->count(); ++r) {
        auto *i = motions->item(r);
        result.push_back({i->data(ClipId).toInt(), joints(i)});
    }
    return result;
}
void CombinePanel::refreshRows() {
    for (int r = 0; r < motions->count(); ++r) {
        auto *i = motions->item(r);
        QSize size(180, i == motions->currentItem() ? 71 : 43);
        if (i->sizeHint() != size)
            i->setSizeHint(size);
    }
    int height = std::max(36, 43 * motions->count() + 34);
    motions->setMinimumHeight(std::min(height, 163));
    motions->setMaximumHeight(height);
    motions->doItemsLayout();
    if (motions->currentItem())
        motions->scrollToItem(motions->currentItem(), QAbstractItemView::EnsureVisible);
    static_cast<MotionList *>(motions)->positionOption();
    QSignalBlocker block(children);
    children->setEnabled(hasActiveLayer());
    children->setChecked(hasActiveLayer() && motions->currentItem()->data(Children).toBool());
    updateCreate();
}
void CombinePanel::updateCreate() {
    bool valid = motions->count() > 0 && !clipName().isEmpty();
    for (int r = 0; valid && r < motions->count(); ++r)
        valid = !joints(motions->item(r)).isEmpty();
    createButton->setEnabled(valid);
}
void CombinePanel::updateDefaultName() {
    if (!customName) {
        QStringList parts{base->currentText()};
        for (int r = 0; r < motions->count(); ++r)
            parts << motions->item(r)->text();
        QString stem = parts.join("_");
        if (motions->count() == 0)
            stem += "_Combined";
        QSet<QString> used;
        for (auto &clip : available)
            used.insert(clip.second.toCaseFolded());
        auto candidate = stem;
        for (int n = 2; used.contains(candidate.toCaseFolded()); ++n)
            candidate = QString("%1 (%2)").arg(stem).arg(n);
        name->setText(candidate);
    }
    updateCreate();
}
void CombinePanel::addMotion(int clip, QString label) {
    auto *i = new QListWidgetItem(label);
    i->setSizeHint({180, 43});
    i->setData(ClipId, clip);
    i->setFlags(i->flags() & ~Qt::ItemIsDropEnabled);
    motions->addItem(i);
    motions->setCurrentItem(i);
    updateDefaultName();
    if (changed)
        changed();
}
void CombinePanel::removeMotion(int row) {
    delete motions->takeItem(row);
    refreshRows();
    updateDefaultName();
    if (changed)
        changed();
}
void CombinePanel::applySelection(QSet<int> hits, Qt::KeyboardModifiers mods, bool point) {
    auto *item = motions->currentItem();
    if (!item)
        return;
    auto mask = joints(item);
    if (mods & Qt::ControlModifier)
        mask.subtract(hits);
    else if (mods & Qt::ShiftModifier)
        mask.unite(hits);
    else if (point) {
        if (!hits.isEmpty() && mask.contains(hits))
            mask.subtract(hits);
        else
            mask.unite(hits);
    } else
        mask = hits;
    if (mask == joints(item))
        return;
    item->setData(Bones, QVariant::fromValue(mask));
    updateCreate();
    if (changed)
        changed();
}
