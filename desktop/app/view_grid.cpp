#include "view_grid.h"
#include "icons.h"
#include <QtWidgets>
ViewGrid::ViewGrid(QWidget *parent) : QWidget(parent) {
    grid = new QGridLayout(this);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(3);
    main = new View;
    grid->addWidget(main, 0, 0);
    main->synchronize = [this] { sync(); };
}
void ViewGrid::addControls(QHBoxLayout *bar) {
    auto *group = controls = new QButtonGroup(this);
    for (bool multi : {false, true}) {
        auto name = multi ? "Quad View" : "Single";
        auto *b = new QPushButton(lineIcon(multi ? Icon::Quad : Icon::Box), name);
        b->setToolTip(multi ? "Top, Perspective, Front and Right views (Ctrl+Alt+Q)"
                            : "Single perspective view (Ctrl+Alt+Q)");
        b->setAccessibleName(name);
        b->setCheckable(true);
        b->setChecked(!multi);
        group->addButton(b, multi ? 1 : 0);
        bar->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, multi] { setQuad(multi); });
    }
    new QShortcut(QKeySequence("Ctrl+Alt+Q"), bar->parentWidget(),
                  [this, group] { group->button(!quad)->click(); });
}
void ViewGrid::enableControls(bool enabled) {
    for (auto *button : controls->buttons())
        button->setEnabled(enabled);
}
QList<View *> ViewGrid::panes() const {
    if (!quad)
        return {main};
    return {sides[0], main, sides[2], sides[3]};
}
void ViewGrid::setQuad(bool enabled) {
    if (quad == enabled)
        return;
    quad = enabled;
    grid->removeWidget(main);
    grid->addWidget(main, 0, quad ? 1 : 0);
    main->paneName = quad ? "Perspective" : "";
    main->setMinimumSize(quad ? QSize(190, 145) : QSize(360, 270));
    if (layoutChanged)
        layoutChanged(quad);
    for (int i : {0, 2, 3}) {
        if (!sides[i]) {
            auto *v = sides[i] = new View;
            v->paneName = i == 0 ? "Top" : i == 2 ? "Front" : "Right";
            v->orthographic = true;
            v->setMinimumSize(190, 145);
            v->yaw = i == 3 ? 90 : 0;
            v->pitch = i == 0 ? 89.999f : 0;
            v->sideNavigation = [this, v] {
                for (auto *side : sides)
                    if (side && side != v) {
                        side->distance = v->distance;
                        side->target = v->target;
                        side->refreshMask();
                    }
            };
            grid->addWidget(v, i / 2, i % 2);
        }
        auto *v = sides[i];
        v->setVisible(quad);
        if (quad) {
            v->target = main->target;
            v->cameraAnchor = main->cameraAnchor;
            v->distance = main->distance;
        }
    }
    for (int i = 0; i < 2; i++) {
        grid->setRowStretch(i, quad || !i ? 1 : 0);
        grid->setColumnStretch(i, quad || !i ? 1 : 0);
    }
    main->refreshMask();
}
void ViewGrid::frameAll(int joint) {
    main->frameJoint(joint);
    for (auto *v : sides)
        if (v && quad) {
            v->target = main->target;
            v->cameraAnchor = main->cameraAnchor;
            v->distance = main->distance;
            v->refreshMask();
        }
}
void ViewGrid::sync() {
    if (!quad)
        return;
    for (auto *v : sides)
        if (v) {
            // Keep the three world axes fixed even when the model supplies a facing direction.
            if (v->scene != main->scene) {
                v->setScene(main->scene, false);
                v->target = main->target;
                v->distance = main->distance;
            } else
                v->target += main->cameraAnchor - v->cameraAnchor;
            v->extent = main->extent;
            v->cameraAnchor = main->cameraAnchor;
            v->clipOrigin = main->clipOrigin;
            v->ground = main->ground;
            v->bones = main->bones;
            v->panTool = main->panTool;
            v->selectionTool = main->selectionTool;
            v->editingMask = main->editingMask;
            v->meshMask = main->meshMask;
            v->selectedBones = main->selectedBones;
            v->drawing = main->drawing;
            v->picked = main->picked;
            v->poseBones = main->poseBones;
            v->inFront = main->inFront;
            v->chain = main->chain;
            v->overlayDraw = main->overlayDraw;
            v->toolEvent = main->toolEvent;
            v->refreshMask();
        }
}
