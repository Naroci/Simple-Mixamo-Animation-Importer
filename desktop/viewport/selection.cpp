#include "view.h"
#include <QMouseEvent>
#include <QHelpEvent>
#include <QPainter>
#include <QRegion>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <limits>

// A bone drives the segment from its pivot toward each child. Leaf bones remain selectable points.
std::vector<View::JointLine> View::projectedBones() const {
    auto vp = cameraMatrix();
    QSet<int> joints;
    for (const auto &skin : scene->skins)
        for (int j : skin.joints)
            joints.insert(j);
    QSet<int> visible;
    if (chain && !selectedBones.empty()) {
        for (int i : selectedBones)
            for (int j = i; j >= 0; j = scene->nodes[j].parent)
                visible.insert(j);
        QSet<int> below = selectedBones;
        for (int j : scene->order)
            if (below.contains(scene->nodes[j].parent))
                below.insert(j);
        visible.unite(below);
    }
    auto clip = [&](int j) { return vp * scene->nodes[j].world.column(3); };
    auto project = [&](QVector4D c) {
        return QPointF((1 + c.x() / c.w()) * width() / 2, (1 - c.y() / c.w()) * height() / 2);
    };
    std::vector<JointLine> lines;
    QSet<int> hasChild;
    for (int j : joints) {
        int p = scene->nodes[j].parent;
        if (!joints.contains(p) || (!visible.empty() && !visible.contains(j)))
            continue;
        auto a = clip(p), b = clip(j);
        if (a.w() <= 0 || b.w() <= 0)
            continue;
        lines.push_back({p, {project(a), project(b)}, a.z() / a.w()});
        hasChild.insert(p);
    }
    for (int j : joints) {
        auto a = clip(j);
        if ((visible.empty() || visible.contains(j)) && !hasChild.contains(j) && a.w() > 0)
            lines.push_back({j, {project(a), project(a)}, a.z() / a.w()});
    }
    std::sort(lines.begin(), lines.end(), [](auto &a, auto &b) { return a.depth > b.depth; });
    return lines;
}
namespace {
double segmentDistance(QLineF line, QPointF point) {
    auto delta = line.p2() - line.p1();
    double len2 = QPointF::dotProduct(delta, delta);
    double t = len2 ? std::clamp(QPointF::dotProduct(point - line.p1(), delta) / len2, 0., 1.) : 0;
    return QLineF(point, line.p1() + delta * t).length();
}
} // namespace
QPolygonF View::selectionShape() const {
    if (selectionTool == SelectionTool::Box && stroke.size() > 1)
        return QPolygonF(QRectF(stroke.first(), stroke.last()).normalized());
    return stroke;
}
namespace {
void drawBone(QPainter &p, QLineF line, bool active) {
    auto a = line.p1(), b = line.p2();
    double len = line.length(), r = std::clamp(len * .11, 2., 11.);
    QColor edge(active ? "#57e7ff" : "#d8dfe6"), dark("#162232");
    if (len > 3) {
        QPointF dir = (b - a) / len, side(-dir.y(), dir.x());
        QPointF base = a + dir * std::min(len * .29, r * 2.15), l = base - side * r, h = base + side * r,
                peak = base + dir * r * .6 - side * r * .15;
        p.setPen(QPen(dark, 3));
        p.setBrush(dark);
        p.drawPolygon(QPolygonF{a, l, b, h});
        auto face = [&](QPointF x, QPointF y, QPointF z, QColor c) {
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawPolygon(QPolygonF{x, y, z});
        };
        face(a, l, peak, active ? "#abf7ff" : "#edf1f4");
        face(a, h, peak, active ? "#229dc9" : "#9aa8b7");
        face(l, peak, b, active ? "#41dafa" : "#c2cad2");
        face(h, peak, b, active ? "#008cc0" : "#697a8a");
        p.setPen(QPen(edge, active ? 1.5 : .7));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(QPolygonF{a, l, b, h});
    }
    auto size = std::clamp(r * .45, 2., 5.);
    for (auto point : {a, b}) {
        QRadialGradient color(point - QPointF(.3, .3) * size, size * 1.6);
        color.setColorAt(0, Qt::white);
        color.setColorAt(.6, edge);
        color.setColorAt(1, dark);
        p.setPen(QPen(dark, 1));
        p.setBrush(color);
        p.drawEllipse(point, size, size);
    }
}
} // namespace
void View::paintSelection(QPainter &p) {
    if (!scene)
        return;
    if (!meshMask && inFront) {
        for (const auto &s : projectedBones()) {
            bool on = selectedBones.contains(s.joint);
            if (poseBones) {
                drawBone(p, s.line, on);
                continue;
            }
            QColor tint = on ? QColor("#23d4ff") : QColor("#c1c7cf");
            p.setPen(QPen(QColor(15, 19, 24, 180), on ? 5 : 3));
            p.drawLine(s.line);
            p.setPen(QPen(tint, on ? 3 : 1.4));
            p.drawLine(s.line);
            p.setBrush(on ? tint : QColor("#42464c"));
            p.drawEllipse(s.line.p1(), on ? 3.5 : 2.5, on ? 3.5 : 2.5);
        }
    }
    if (draggingMask && selectionTool != SelectionTool::Point) {
        auto polygon = selectionShape();
        p.setBrush(QColor(130, 180, 220, 16));
        p.setPen(QPen(Qt::white, 1.5, Qt::DashLine));
        p.drawPolygon(polygon);
    }
}
QSet<int> View::boneHits(const QPolygonF &shape, bool point) const {
    QSet<int> hits;
    double closest = 8;
    for (const auto &s : projectedBones()) {
        if (point) {
            // Slightly prefer a pivot over an equally close neighbouring shaft.
            double d = std::min(segmentDistance(s.line, shape.first()) + 0.4,
                                QLineF(s.line.p1(), shape.first()).length());
            if (d <= closest) {
                closest = d;
                hits = {s.joint};
            }
        } else {
            bool hit = shape.containsPoint(s.line.p1(), Qt::OddEvenFill) ||
                       shape.containsPoint(s.line.p2(), Qt::OddEvenFill);
            for (int i = 0; !hit && i < shape.size(); ++i)
                hit = s.line.intersects(QLineF(shape[i], shape[(i + 1) % shape.size()]), nullptr) ==
                      QLineF::BoundedIntersection;
            if (hit)
                hits.insert(s.joint);
        }
    }
    return hits;
}
QSet<int> View::meshHits(const QPolygonF &shape, bool point) {
    QSet<int> hits;
    if (!ready || !scene || shape.isEmpty())
        return hits;
    makeCurrent();
    if (dirty)
        upload();
    prepareMaskBuffer();
    if (!maskBuffer->isValid()) {
        doneCurrent();
        return hits;
    }
    const auto size = maskBuffer->size();
    const double dpr = devicePixelRatioF();
    QRegion region;
    if (point)
        region = QRect(QPoint(qFloor(shape.first().x() * dpr), qFloor(shape.first().y() * dpr)), QSize(1, 1));
    else
        region = QRegion(QTransform::fromScale(dpr, dpr).map(shape).toPolygon(), Qt::OddEvenFill);
    region &= QRect(QPoint(), size);
    if (region.isEmpty()) {
        glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
        doneCurrent();
        return hits;
    }
    maskBuffer->bind();
    glViewport(0, 0, size.width(), size.height());
    const bool dither = glIsEnabled(GL_DITHER), blend = glIsEnabled(GL_BLEND);
    glDisable(GL_BLEND);
    glDisable(GL_DITHER);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    renderMeshes(pickProgram, cameraMatrix());
    auto box = region.boundingRect();
    std::vector<uchar> pixels(qsizetype(box.width()) * box.height() * 4);
    glReadPixels(box.x(), size.height() - box.bottom() - 1, box.width(), box.height(), GL_RGBA,
                 GL_UNSIGNED_BYTE, pixels.data());
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
    if (dither)
        glEnable(GL_DITHER);
    if (blend)
        glEnable(GL_BLEND);
    doneCurrent();
    for (const QRect &rect : region)
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            auto row = pixels.data() + 4 * qsizetype(box.bottom() - y) * box.width();
            for (int x = rect.left(); x <= rect.right(); ++x) {
                auto px = row + 4 * (x - box.left());
                int id = px[0] + (px[1] << 8) + (px[2] << 16);
                if (id)
                    hits.insert(id - 1);
            }
        }
    return hits;
}
void View::cancelGesture() {
    if (!draggingMask)
        return;
    draggingMask = false;
    stroke.clear();
    refreshMask();
    if (auto notify = drawing)
        notify(false);
}
void View::mouseReleaseEvent(QMouseEvent *e) {
    if (!draggingMask || e->button() != Qt::LeftButton)
        return;
    if (selectionTool == SelectionTool::Box && stroke.size() > 1)
        stroke.last() = e->position();
    else
        stroke << e->position();
    auto shape = selectionShape();
    bool point = selectionTool == SelectionTool::Point ||
                 stroke.boundingRect().width() + stroke.boundingRect().height() < 5;
    if (point)
        shape = {e->position()};
    if (!shape.isEmpty() && (point || shape.size() >= 3)) {
        auto hits = meshMask ? meshHits(shape, point) : boneHits(shape, point);
        if (poseBones && !meshMask && hits.empty() && point)
            hits = meshHits(shape, point);
        if (auto deliver = picked)
            deliver(hits, e->modifiers(), point);
    }
    cancelGesture();
}
bool View::event(QEvent *e) {
    // A redraw can synchronize the side panes and replace their callbacks.
    if (auto handle = toolEvent;
        handle &&
        (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease ||
         e->type() == QEvent::MouseMove || e->type() == QEvent::KeyPress) &&
        handle(*this, e))
        return true;
    if (e->type() == QEvent::ToolTip && editingMask && !meshMask && scene && !draggingMask) {
        auto *help = static_cast<QHelpEvent *>(e);
        auto hits = boneHits(QPolygonF{QPointF(help->pos())}, true);
        if (hits.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(help->globalPos(), scene->nodes[*hits.begin()].name, this);
        return true;
    }
    return QOpenGLWidget::event(e);
}
void View::keyPressEvent(QKeyEvent *e) {
    if (editingMask && !draggingMask && e->key() == Qt::Key_F) {
        frameJoint(poseBones && !selectedBones.empty() ? *selectedBones.begin() : -1);
        e->accept();
        return;
    }

    if (e->key() == Qt::Key_Escape && draggingMask) {
        cancelGesture();
        return;
    }
    QOpenGLWidget::keyPressEvent(e);
}
