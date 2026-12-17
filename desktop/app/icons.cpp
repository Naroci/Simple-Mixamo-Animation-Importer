#include "icons.h"
#include <QPainter>
#include <QPixmap>
#include <QPainterPath>

QIcon lineIcon(Icon icon) {
    QPixmap pixmap(48, 48);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2, 2);
    p.setPen(QPen(QColor("#e6ebf4"), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    auto path = [&](std::initializer_list<QPointF> points) { p.drawPolyline(QPolygonF(points)); };
    switch (icon) {
    case Icon::Undo:
    case Icon::Redo: {
        if (icon == Icon::Redo) {
            p.translate(24, 0);
            p.scale(-1, 1);
        }
        path({{9, 3}, {2, 10}, {9, 17}});
        QPainterPath curve;
        curve.moveTo(2, 10);
        curve.cubicTo(14, 10, 21, 8, 21, 21);
        p.drawPath(curve);
        break;
    }
    case Icon::Clock:
        p.drawEllipse(QPointF(12, 12), 9, 9);
        path({{12, 6}, {12, 12}, {17, 15}});
        break;
    case Icon::Quad:
        for (int x : {2, 13})
            for (int y : {2, 13})
                p.drawRoundedRect(x, y, 9, 9, 1, 1);
        break;
    case Icon::Rotate:
        p.drawArc(4, 4, 16, 16, 40 * 16, 285 * 16);
        path({{17, 2}, {19, 8}, {13, 8}});
        break;
    case Icon::Scale:
        p.drawRect(3, 14, 7, 7);
        p.drawLine(10, 14, 21, 3);
        path({{13, 3}, {21, 3}, {21, 11}});
        break;
    case Icon::Mesh:
        path({{3, 7}, {12, 2}, {21, 7}, {21, 17}, {12, 22}, {3, 17}, {3, 7}, {12, 12}, {21, 7}});
        p.drawLine(12, 12, 12, 22);
        break;
    case Icon::Front:
        path({{2, 12}, {6, 7}, {12, 5}, {18, 7}, {22, 12}, {18, 17}, {12, 19}, {6, 17}, {2, 12}});
        p.drawEllipse(QPointF(12, 12), 3, 3);
        break;
    case Icon::Chain:
        for (QPoint pt : {QPoint(4, 18), QPoint(10, 7), QPoint(20, 14)})
            p.drawEllipse(pt, 2, 2);
        path({{5, 16}, {9, 9}});
        path({{12, 8}, {18, 13}});
        break;
    case Icon::Transfer:
        path({{3, 7}, {21, 7}, {16, 2}});
        path({{21, 17}, {3, 17}, {8, 22}});
        break;
    case Icon::Open:
        path({{2, 19}, {2, 5}, {9, 5}, {11, 8}, {19, 8}, {19, 10}});
        path({{2, 19}, {6, 11}, {22, 11}, {18, 19}, {2, 19}});
        break;
    case Icon::Add:
        p.drawLine(12, 3, 12, 21);
        p.drawLine(3, 12, 21, 12);
        break;
    case Icon::Save:
        path({{3, 3}, {17, 3}, {21, 7}, {21, 21}, {3, 21}, {3, 3}});
        p.drawRect(7, 3, 8, 6);
        p.drawRect(7, 14, 10, 7);
        break;
    case Icon::Export:
        path({{3, 12}, {3, 20}, {21, 20}, {21, 12}});
        p.drawLine(12, 15, 12, 3);
        path({{7, 8}, {12, 3}, {17, 8}});
        break;
    case Icon::Clip:
        p.drawRoundedRect(2, 4, 20, 16, 1, 1);
        p.drawLine(7, 4, 7, 20);
        p.drawLine(17, 4, 17, 20);
        for (int y : {9, 15}) {
            p.drawLine(2, y, 7, y);
            p.drawLine(17, y, 22, y);
        }
        break;
    case Icon::Rename:
        path({{3, 21}, {5, 15}, {17, 3}, {21, 7}, {9, 19}, {3, 21}});
        p.drawLine(15, 5, 19, 9);
        break;
    case Icon::Delete:
        path({{5, 7}, {6, 21}, {18, 21}, {19, 7}});
        p.drawLine(3, 6, 21, 6);
        p.drawLine(9, 3, 15, 3);
        p.drawLine(10, 10, 10, 18);
        p.drawLine(14, 10, 14, 18);
        break;
    case Icon::Orbit:
        p.setBrush(QColor("#e6ebf4"));
        path({{4, 2}, {19, 13}, {12, 14}, {15, 20}, {12, 22}, {9, 15}, {4, 20}, {4, 2}});
        break;
    case Icon::Pan:
        p.drawLine(12, 2, 12, 22);
        p.drawLine(2, 12, 22, 12);
        path({{9, 5}, {12, 2}, {15, 5}});
        path({{9, 19}, {12, 22}, {15, 19}});
        path({{5, 9}, {2, 12}, {5, 15}});
        path({{19, 9}, {22, 12}, {19, 15}});
        break;
    case Icon::Skeleton:
        p.drawEllipse(QPointF(12, 4), 2, 2);
        path({{4, 12}, {8, 9}, {12, 8}, {16, 9}, {20, 12}});
        path({{12, 7}, {12, 14}, {8, 21}});
        p.drawLine(12, 14, 16, 21);
        break;
    case Icon::Box:
        p.drawRoundedRect(3, 5, 18, 14, 1, 1);
        break;
    case Icon::Lasso: {
        QPainterPath loop;
        loop.moveTo(6, 18);
        loop.cubicTo(-2, 11, 6, 1, 15, 3);
        loop.cubicTo(26, 6, 21, 18, 10, 19);
        loop.cubicTo(5, 20, 4, 17, 6, 16);
        loop.cubicTo(9, 14, 11, 20, 6, 22);
        p.drawPath(loop);
        break;
    }
    case Icon::Frame:
        path({{3, 9}, {3, 3}, {9, 3}});
        path({{15, 3}, {21, 3}, {21, 9}});
        path({{21, 15}, {21, 21}, {15, 21}});
        path({{9, 21}, {3, 21}, {3, 15}});
        break;
    }
    p.end();
    QIcon result(pixmap);
    QPixmap disabled(pixmap.size());
    disabled.fill(Qt::transparent);
    QPainter dim(&disabled);
    dim.setOpacity(.45);
    dim.drawPixmap(0, 0, pixmap);
    dim.end();
    result.addPixmap(disabled, QIcon::Disabled);
    return result;
}
