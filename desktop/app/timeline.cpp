#include "timeline.h"
#include <QMouseEvent>
#include <QPainter>
#include <algorithm>
Timeline::Timeline(QWidget *parent) : QWidget(parent) {
    setMinimumHeight(76);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}
void Timeline::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    int start = 130, end = width() - 28, track = 45;
    p.fillRect(rect(), QColor("#1a1d23"));
    p.setPen(QColor("#b1bdcb"));
    p.drawText(QRect(12, track, 110, 24), Qt::AlignVCenter,
               fontMetrics().elidedText(name, Qt::ElideRight, 106));
    p.fillRect(QRect(start, track, end - start, 20), QColor(duration > 0 ? "#364e71" : "#272b34"));
    if (duration <= 0 || end <= start)
        return;
    int ticks = std::clamp((end - start) / 80, 2, 10);
    for (int i = 0; i <= ticks * 5; ++i) {
        double x = start + (end - start) * i / (ticks * 5.);
        bool major = i % 5 == 0;
        p.setPen(QColor(major ? "#9fa9b8" : "#57606d"));
        p.drawLine(QPointF(x, track - 2), QPointF(x, track - (major ? 13 : 7)));
        if (major)
            p.drawText(QRectF(x - 32, 4, 64, 19), Qt::AlignCenter,
                       QString::number(duration * i / (ticks * 5.), 'f', 2) + " s");
    }
    double x = start + (end - start) * std::clamp(seconds / duration, 0., 1.);
    p.setPen(QPen(QColor("#439eff"), 2));
    p.drawLine(QPointF(x, 30), QPointF(x, height()));
    p.setBrush(QColor("#439eff"));
    p.drawPolygon(QPolygonF{{x - 5, 26}, {x + 5, 26}, {x, 34}});
}
void Timeline::scrub(double x) {
    if (duration > 0 && seek)
        seek(std::clamp((x - 130) / std::max(1, width() - 158), 0., 1.) * duration);
}
void Timeline::mousePressEvent(QMouseEvent *e) { scrub(e->position().x()); }
void Timeline::mouseMoveEvent(QMouseEvent *e) {
    if (e->buttons() & Qt::LeftButton)
        scrub(e->position().x());
}
