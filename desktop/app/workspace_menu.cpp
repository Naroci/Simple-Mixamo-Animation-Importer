#include "workspace_menu.h"
#include "icons.h"
#include <QtWidgets>
#include <algorithm>

namespace {
struct Workspace {
    Icon icon;
    const char *name;
    const char *description;
};
constexpr Workspace spaces[] = {{Icon::Clip, "Clips", "Browse and combine"},
                                {Icon::Rename, "Animation Editor", "Edit poses and keys"},
                                {Icon::Transfer, "Transfer Motion", "Map bones and parts"},
                                {Icon::Frame, "In Place", "Lock movement axes"}};

void drawLabel(QPainter &p, int x, int baseline, const QString &text, int pixels, QColor color,
               bool bold = false) {
    auto font = p.font();
    font.setPixelSize(pixels);
    font.setWeight(bold ? QFont::DemiBold : QFont::Normal);
    p.setFont(font);
    p.setPen(color);
    p.drawText(x, baseline, text);
}

class TilePanel final : public QFrame {
  public:
    explicit TilePanel(QWidget *parent) : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint) {
        setObjectName("workspaceMenu");
        setAttribute(Qt::WA_TranslucentBackground);
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(QColor("#22262d"));
        p.setPen(QColor("#535d68"));
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 7, 7);
    }
};

class Tile final : public QPushButton {
  public:
    explicit Tile(const Workspace &item) : QPushButton(lineIcon(item.icon), item.name) {
        setFixedSize(191, 84);
        setAccessibleName(text());
        setAccessibleDescription(item.description);
        setCheckable(true);
        setAutoExclusive(true);
        setFocusPolicy(Qt::StrongFocus);
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled())
            p.setOpacity(.42);
        bool highlight = isEnabled() && (underMouse() || hasFocus());
        p.setBrush(QColor(isChecked() ? "#203f5c" : highlight ? "#393f49" : "#2e333c"));
        p.setPen(QColor(isChecked() || highlight ? "#55adff" : "#424954"));
        p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 5, 5);
        icon().paint(&p, 12, 10, 21, 21);
        drawLabel(p, 13, 51, text(), 14, "#f1f5fa", true);
        drawLabel(p, 13, 71, accessibleDescription(), 12, isChecked() ? "#b4dcff" : "#b7c3d2");
        if (isChecked()) {
            p.setPen(QPen(QColor("#75c2ff"), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygon{{159, 19}, {164, 24}, {174, 14}});
        }
    }
};
} // namespace

WorkspaceMenu::WorkspaceMenu(QWidget *parent) : QToolButton(parent), popup(new TilePanel(this)) {
    setObjectName("workspaceButton");
    setAccessibleName("Workspace");
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(206, 62);
    auto *grid = new QGridLayout(popup);
    grid->setContentsMargins(9, 9, 9, 9);
    grid->setSpacing(8);
    grid->setSizeConstraint(QLayout::SetFixedSize);
    popup->installEventFilter(this);
    for (int i = 0; i < 4; ++i) {
        auto *tile = tiles[i] = new Tile(spaces[i]);
        grid->addWidget(tile, i / 2, i % 2);
        tile->installEventFilter(this);
        connect(tile, &QPushButton::clicked, this, [this, i] {
            popup->hide();
            // The draft confirmation may be cancelled. Only the window commits a change.
            tiles[active]->setChecked(true);
            if (i != active && select)
                select(i);
        });
    }
    connect(this, &QToolButton::clicked, this, &WorkspaceMenu::showTiles);
    setState(0, false, false);
}
void WorkspaceMenu::setState(int current, bool hasModel, bool hasClip) {
    active = current;
    tiles[active]->setChecked(true);
    tiles[1]->setEnabled(hasModel);
    tiles[2]->setEnabled(hasModel);
    tiles[3]->setEnabled(hasClip);
    setIcon(tiles[active]->icon());
    setText(tiles[active]->text());
    setAccessibleDescription(text());
    setToolTip("Switch workspace · " + text());
    update();
}
void WorkspaceMenu::showTiles() {
    popup->setAttribute(Qt::WA_NoMouseReplay, false);
    popup->adjustSize();
    const QRect bounds = screen()->availableGeometry();
    auto pos = mapToGlobal(QPoint(width() - popup->width(), height() + 1));
    if (pos.y() + popup->height() > bounds.bottom() + 1)
        pos.setY(mapToGlobal(QPoint(0, -popup->height())).y());
    popup->move(
        std::clamp(pos.x(), bounds.left(), std::max(bounds.left(), bounds.right() + 1 - popup->width())),
        std::max(bounds.top(), pos.y()));
    popup->show();
    tiles[active]->setFocus(Qt::PopupFocusReason);
    update();
}
void WorkspaceMenu::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    bool open = popup->isVisible();
    if (!isEnabled())
        p.setOpacity(.5);
    if (open || underMouse() || hasFocus())
        p.fillRect(rect(), QColor("#303a45"));
    if (open || hasFocus())
        p.fillRect(0, height() - 3, width(), 3, QColor("#55adff"));
    icon().paint(&p, 14, 19, 24, 24);
    drawLabel(p, 49, 24, "Workspace", 12, "#b5c6d7");
    drawLabel(p, 49, 45, text(), 15, "#f1f6fc", true);
    p.setPen(QPen(QColor("#ccdae8"), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const int d = open ? 3 : -3;
    p.drawPolyline(QPolygon{{181, 31 + d}, {187, 31 - d}, {193, 31 + d}});
}
void WorkspaceMenu::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Down || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        showTiles();
    else
        QToolButton::keyPressEvent(e);
}
bool WorkspaceMenu::eventFilter(QObject *obj, QEvent *event) {
    if (obj == popup && event->type() == QEvent::Hide)
        update();
    if (obj == popup && event->type() == QEvent::MouseButtonPress) {
        auto global = static_cast<QMouseEvent *>(event)->globalPosition().toPoint();
        if (rect().contains(mapFromGlobal(global)))
            popup->setAttribute(Qt::WA_NoMouseReplay);
    }
    if (event->type() != QEvent::KeyPress)
        return false;
    auto key = static_cast<QKeyEvent *>(event)->key();
    int index = active;
    for (int i = 0; i < 4; ++i)
        if (obj == tiles[i])
            index = i;
    int next = index;
    switch (key) {
    case Qt::Key_Escape:
        popup->hide();
        setFocus(Qt::ShortcutFocusReason);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        tiles[index]->click();
        return true;
    case Qt::Key_Left:
    case Qt::Key_Right:
        next = index ^ 1;
        break;
    case Qt::Key_Up:
    case Qt::Key_Down:
        next = index ^ 2;
        break;
    default:
        return false;
    }
    if (tiles[next]->isEnabled())
        tiles[next]->setFocus(Qt::TabFocusReason);
    return true;
}
