#include "tracks.h"
#include "icons.h"
#include <QtWidgets>
#include <cmath>
int propertyIndex(Property path) {
    return path == Property::Translation ? 0 : path == Property::Rotation ? 1 : 2;
}
Channel *findChannel(Clip &clip, TrackId id) {
    for (auto &c : clip.channels)
        if (c.node == id.node && propertyIndex(c.path) == id.property)
            return &c;
    return nullptr;
}
Channel &addChannel(Clip &clip, TrackId id) {
    if (auto *c = findChannel(clip, id))
        return *c;
    return clip.channels.emplace_back(Channel{id.node, paths[id.property], "LINEAR", {}, {}});
}
Tracks::Tracks(Scene &s, Clip &c) : scene(s), clip(c) {
    setObjectName("propertyTracks");
    setFrameStyle(QFrame::NoFrame);
    setMinimumHeight(135);
    setFocusPolicy(Qt::StrongFocus);
    setToolTip("Double-click to insert a key · Shift-click to select several · Drag a group diamond to move "
               "its keys");
}
int Tracks::nameWidth() const { return std::clamp(width() / 4, 218, 306); }
float Tracks::pixelsPerSecond() const {
    return std::max(40, viewport()->width() - nameWidth() - 171) * zoom / std::max(.001f, clip.duration);
}
int Tracks::x(float t) const {
    return nameWidth() + 21 + qRound(t * pixelsPerSecond()) - horizontalScrollBar()->value();
}
float Tracks::snapped(float t) const {
    float step = snap * clip.frameStep;
    if (t >= clip.duration)
        return clip.duration;
    return std::clamp(step > 0 ? std::round(t / step) * step : t, 0.f, clip.duration);
}
float Tracks::timeAt(int px) const { return snapped((px - x(0)) / pixelsPerSecond()); }
std::set<float> Tracks::times(TrackId id) const {
    std::set<float> result;
    for (auto &c : clip.channels)
        if (c.node == id.node && (id.property < 0 || id.property == propertyIndex(c.path)))
            result.insert(c.time.begin(), c.time.end());
    return result;
}
void Tracks::rebuild(bool follow) {
    rows.clear();
    QList<int> nodes;
    for (auto &ch : clip.channels)
        if (!nodes.contains(ch.node))
            nodes.append(ch.node);
    if (current.node >= 0 && !nodes.contains(current.node))
        nodes.prepend(current.node);
    for (int j : nodes) {
        if (onlySelected && !selected.contains(j))
            continue;
        auto label = nodeLabel(scene, j);
        bool matches = label.contains(filter, Qt::CaseInsensitive);
        QList<TrackId> children;
        for (int k = 0; k < 3; k++)
            if (findChannel(clip, {j, k}) && (matches || properties[k].contains(filter, Qt::CaseInsensitive)))
                children.append({j, k});
        if (!matches && children.empty())
            continue;
        rows.append({j, -1});
        if (expanded.contains(j) || !filter.isEmpty())
            rows += children;
    }
    int h = std::max(1, viewport()->height() - 40);
    verticalScrollBar()->setRange(0, std::max(0, int(rows.size() * rowHeight) - h));
    verticalScrollBar()->setPageStep(h);
    verticalScrollBar()->setSingleStep(rowHeight);
    horizontalScrollBar()->setRange(0, qRound(pixelsPerSecond() * clip.duration * (1 - 1 / zoom)));
    horizontalScrollBar()->setPageStep(std::max(1, viewport()->width() - nameWidth() - 171));
    if (follow) {
        int index = rows.indexOf(current);
        if (index < 0)
            index = rows.indexOf({current.node, -1});
        if (index >= 0) {
            int pos = index * rowHeight;
            int scroll = verticalScrollBar()->value();
            if (pos < scroll)
                verticalScrollBar()->setValue(pos);
            else if (pos + rowHeight > scroll + h)
                verticalScrollBar()->setValue(pos + rowHeight - h);
        }
    }
    viewport()->update();
}
void Tracks::resizeEvent(QResizeEvent *e) {
    QAbstractScrollArea::resizeEvent(e);
    rebuild();
}
void Tracks::scrollContentsBy(int, int) { viewport()->update(); }
void Tracks::paintEvent(QPaintEvent *) {
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing);
    int w = viewport()->width(), h = viewport()->height(), left = nameWidth(), right = w - 126;
    QColor text("#e7edf4"), muted("#a5b3c3"), sky("#71baff"), cyan("#30d5fa"), gold("#ffc560");
    auto label = [&](QRect r, QString s, QColor color, bool bold = false, int align = Qt::AlignLeft) {
        auto f = p.font();
        f.setBold(bold);
        f.setPixelSize(14);
        p.setFont(f);
        p.setPen(color);
        p.drawText(r, align | Qt::AlignVCenter, p.fontMetrics().elidedText(s, Qt::ElideRight, r.width()));
    };
    auto diamond = [&](int px, int py, int r, QColor color, bool hollow) {
        p.setPen(QPen(hollow ? color : QColor("#10171f"), 1.3));
        p.setBrush(hollow ? QBrush(Qt::NoBrush) : QBrush(color));
        p.drawPolygon(
            QPolygon{QPoint(px - r, py), QPoint(px, py - r), QPoint(px + r, py), QPoint(px, py + r)});
    };
    p.fillRect(viewport()->rect(), QColor("#1a1e24"));
    p.save();
    p.setClipRect(0, 40, w, h - 40);
    int scroll = verticalScrollBar()->value();
    auto joints = jointsOf(scene);
    for (int r = scroll / rowHeight; r < rows.size(); r++) {
        int y = 40 + r * rowHeight - scroll, cy = y + rowHeight / 2;
        if (y >= h)
            break;
        auto id = rows[r];
        bool parent = id.property < 0, active = id == current;
        if (parent || active)
            p.fillRect(0, y, w, rowHeight,
                       QColor(active                    ? "#234869"
                              : id.node == current.node ? "#253643"
                                                        : "#252a32"));
        p.setPen(QColor("#343c46"));
        p.drawLine(0, y, w, y);
        if (parent) {
            label({11, y, 20, rowHeight}, expanded.contains(id.node) ? "▾" : "▸", muted, true);
            lineIcon(joints.contains(id.node) ? Icon::Chain : Icon::Mesh).paint(&p, 34, cy - 9, 18, 18);
            label({60, y, left - 102, rowHeight}, nodeLabel(scene, id.node),
                  id.node == current.node ? cyan : text, true);
            label({left - 40, y, 30, rowHeight}, "＋", muted, true, Qt::AlignCenter);
        } else {
            auto *c = findChannel(clip, id);
            if (!c)
                continue;
            p.setPen(QColor("#52606f"));
            p.drawLine(43, y, 43, cy);
            p.drawLine(43, cy, 58, cy);
            const Icon icons[] = {Icon::Pan, Icon::Rotate, Icon::Scale};
            lineIcon(icons[id.property]).paint(&p, 64, cy - 8, 16, 16);
            label({90, y, left - 130, rowHeight}, properties[id.property], text, active);
            bool on = keyAt(*c, seconds) >= 0;
            diamond(left - 25, cy, 6, on ? gold : muted, !on);
            QString mode = c->interpolation == "STEP"     ? "Step"
                           : c->interpolation == "LINEAR" ? "Linear"
                                                          : "Cubic";
            label({right + 14, y, 84, rowHeight}, mode, active ? text : muted);
            label({w - 24, y, 22, rowHeight}, "▾", muted);
        }
        p.save();
        p.setClipRect(left, y, right - left, rowHeight, Qt::IntersectClip);
        for (float t : times(id)) {
            bool sel = keys.contains({id, t}) || (active && std::abs(t - seconds) < 1e-5f);
            if (parent)
                for (int k = 0; k < 3; k++)
                    sel |= keys.contains({{id.node, k}, t});
            if (x(t) < left - 9 || x(t) > right + 9)
                continue;
            diamond(x(t), cy, parent ? 5 : sel ? 8 : 6, sel ? gold : active ? sky : muted, parent);
            if (sel && dragging && delta != 0)
                diamond(x(t + delta), cy, 7, gold, false);
        }
        p.restore();
    }
    p.restore();
    p.fillRect(0, 0, w, 40, QColor("#232831"));
    label({right + 8, 0, 116, 40}, "Interpolation", muted, true);
    p.setPen(QColor("#414953"));
    for (int col : {left, right})
        p.drawLine(col, 0, col, h);
    p.setClipRect(left, 0, right - left, h);
    float step = clip.frameStep;
    int major = std::max(1, qCeil(72 / (pixelsPerSecond() * step)));
    int minor = std::max(1, major / 5);
    int first = std::max(0, int(-x(0) / (pixelsPerSecond() * step * major))) * major;
    for (int k = first; k * step <= clip.duration + .00001f && x(k * step) <= right + 20; k += major) {
        int px = x(k * step);
        label({px - 33, 0, 66, 27}, QString::number(k), muted, false, Qt::AlignCenter);
        for (int j = 0; j < major && step * (k + j) <= clip.duration + .00001f; j += minor) {
            int n = x((k + j) * step);
            p.setPen(j ? QColor("#58626e") : muted);
            p.drawLine(n, j ? 34 : 29, n, 40);
            p.setPen(QColor(150, 175, 201, j ? 15 : 42));
            p.drawLine(n, 40, n, h);
        }
    }
    int px = x(seconds);
    p.setPen(QPen(sky, 1.5));
    p.drawLine(px, 30, px, h);
    p.setBrush(QColor("#2377c9"));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(px - 20, 4, 40, 24, 4, 4);
    p.drawPolygon(QPolygon{QPoint(px - 7, 27), QPoint(px + 7, 27), QPoint(px, 36)});
    label({px - 20, 4, 40, 24}, QString::number(qRound(seconds / step)), text, true, Qt::AlignCenter);
}
void Tracks::chooseProperty(int node, QPoint global) {
    QMenu menu(this);
    for (int i = 0; i < 3; i++)
        menu.addAction(properties[i], [this, node, i] { choose({node, i}); });
    menu.exec(global);
}
void Tracks::mousePressEvent(QMouseEvent *e) {
    int px = e->pos().x(), py = e->pos().y();
    int right = viewport()->width() - 126;
    if (py < 40) {
        if (px > nameWidth() && px < right) {
            scrubbing = true;
            seek(timeAt(px));
        }
        return;
    }
    int row = (py - 40 + verticalScrollBar()->value()) / rowHeight;
    if (row >= rows.size())
        return;
    auto id = rows[row];
    if (px < nameWidth()) {
        if (id.property < 0 && px > nameWidth() - 45) {
            chooseProperty(id.node, e->globalPosition().toPoint());
            return;
        }
        if (id.property < 0 && px < 35) {
            if (expanded.contains(id.node))
                expanded.remove(id.node);
            else
                expanded.insert(id.node);
            rebuild();
            return;
        }
        keys.clear();
        choose(id);
        if (id.property >= 0 && px > nameWidth() - 45)
            insert(id);
        return;
    }
    if (px >= right) {
        if (id.property >= 0) {
            QMenu menu(this);
            for (QString m : {"Linear", "Step"})
                menu.addAction(m, [this, id, m] { interpolation(id, m.toUpper()); });
            menu.exec(e->globalPosition().toPoint());
        }
        return;
    }
    float nearest = -1;
    int dist = 10;
    for (float t : times(id))
        if (std::abs(px - x(t)) < dist) {
            dist = std::abs(px - x(t));
            nearest = t;
        }
    bool multi = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    if (nearest < 0) {
        keys.clear();
        if (seek(timeAt(px)))
            choose(id);
        scrubbing = true;
        return;
    }
    if (!seek(nearest))
        return;
    choose(id);
    std::set<KeyId> hit;
    for (auto &c : clip.channels)
        if (c.node == id.node && (id.property < 0 || id.property == propertyIndex(c.path)) &&
            keyAt(c, nearest) >= 0)
            hit.insert({{id.node, propertyIndex(c.path)}, nearest});
    if (!multi && !std::includes(keys.begin(), keys.end(), hit.begin(), hit.end()))
        keys.clear();
    for (auto key : hit) {
        if (multi && keys.contains(key))
            keys.erase(key);
        else
            keys.insert(key);
    }
    viewport()->update();
    if (e->button() == Qt::RightButton) {
        QMenu menu(this);
        for (QString action : {"Copy", "Duplicate", "Paste", "Delete"})
            menu.addAction(action, [this, action] { command(action); });
        menu.exec(e->globalPosition().toPoint());
        return;
    }
    start = px;
    delta = 0;
    dragging = !keys.empty();
}
void Tracks::mouseDoubleClickEvent(QMouseEvent *e) {
    int row = (e->pos().y() - 40 + verticalScrollBar()->value()) / rowHeight;
    if (e->pos().y() >= 40 && row < rows.size() && e->pos().x() > nameWidth() &&
        e->pos().x() < viewport()->width() - 126 && rows[row].property >= 0) {
        auto id = rows[row];
        if (seek(timeAt(e->pos().x())))
            insert(id);
    }
}
void Tracks::mouseMoveEvent(QMouseEvent *e) {
    if (scrubbing)
        seek(timeAt(e->pos().x()));
    if (dragging) {
        delta = snapped(seconds + (e->pos().x() - start) / pixelsPerSecond()) - seconds;
        for (auto &k : keys)
            delta = std::clamp(delta, -k.time, clip.duration - k.time);
        viewport()->update();
    }
}
void Tracks::mouseReleaseEvent(QMouseEvent *) {
    scrubbing = false;
    if (dragging && std::abs(delta) > 1e-6f)
        moveKeys(delta);
    dragging = false;
    delta = 0;
    viewport()->update();
}
