#include "Shape.h"

#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QApplication>
#include <QIconEngine>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTransform>

#include <cmath>

namespace updraft::ui_style
{

void Shape::paintGlyph(QPainter& painter, Glyph g, const QRectF& rect, const QColor& color)
{
    const Shape s = shapeFor(g);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal k = std::min(rect.width(), rect.height()) / 24.0;
    painter.translate(rect.center() - QPointF(12 * k, 12 * k));
    painter.scale(k, k);
    // a little heavier when small, so 16 px icons do not look faint
    const qreal w = k < 0.8 ? 2.0 : 1.75;
    painter.setPen(QPen(color, w, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(s.stroke);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPath(s.fill);
    painter.restore();
}

void Shape::poly(QPainterPath& p, std::initializer_list<QPointF> pts, bool close)
{
    auto it = pts.begin();
    p.moveTo(*it++);

    for (; it != pts.end(); ++it)
    {
        p.lineTo(*it);
    }

    if (close)
    {
        p.closeSubpath();
    }
}

void Shape::arcHead(QPainterPath& p, qreal cx, qreal cy, qreal r, qreal deg, bool ccw)
{
    const QPointF tip = onCircle(cx, cy, r, deg);
    const qreal a = qDegreesToRadians(deg);
    // tangent in the direction of travel (screen coordinates: y down)
    const QPointF t = ccw ? QPointF(-std::sin(a), -std::cos(a)) : QPointF(std::sin(a), std::cos(a));
    const QPointF n(std::cos(a), -std::sin(a)); // outward normal
    const qreal L = 4.2;
    p.moveTo(tip - t * L + n * L * 0.15);
    p.lineTo(tip);
    p.lineTo(tip - t * L * 0.15 - n * L);
}

Shape Shape::shapeFor(Glyph g)
{
    Shape s;

    QPainterPath& p = s.stroke;
    switch (g)
    {
    case Glyph::Update:
        poly(p, { { 12, 3.5 }, { 12, 14.5 } });
        poly(p, { { 7.5, 10 }, { 12, 14.5 }, { 16.5, 10 } });
        poly(p, { { 4, 14.5 }, { 4, 19.8 }, { 20, 19.8 }, { 20, 14.5 } });
        break;
    case Glyph::Rollback:
        arc(p, 12, 12.5, 7.5, 150, -290);
        arcHead(p, 12, 12.5, 7.5, 150, true);
        break;
    case Glyph::Refresh: // the rollback arrow, mirrored: clockwise
        arc(p, 12, 12.5, 7.5, 150, -290);
        arcHead(p, 12, 12.5, 7.5, 150, true);
        p = QTransform(-1, 0, 0, 1, 24, 0).map(p);
        break;
    case Glyph::Channel:
        circle(p, 6.5, 5.5, 2.2);
        circle(p, 6.5, 18.5, 2.2);
        circle(p, 17.5, 7.5, 2.2);
        poly(p, { { 6.5, 7.7 }, { 6.5, 16.3 } });
        p.moveTo(17.5, 9.7);
        p.cubicTo(17.5, 14, 6.5, 12, 6.5, 16.3);
        break;
    case Glyph::Pause:
        poly(p, { { 9, 6 }, { 9, 18 } });
        poly(p, { { 15, 6 }, { 15, 18 } });
        break;
    case Glyph::Play:
        poly(p, { { 8, 5.5 }, { 18.5, 12 }, { 8, 18.5 } }, true);
        break;
    case Glyph::Cancel:
        poly(p, { { 7, 7 }, { 17, 17 } });
        poly(p, { { 17, 7 }, { 7, 17 } });
        break;
    case Glyph::Check:
        circle(p, 12, 12, 9);
        poly(p, { { 8, 12.3 }, { 10.9, 15.2 }, { 16.2, 9.4 } });
        break;
    case Glyph::Alert:
        poly(p, { { 12, 3.8 }, { 21, 19.6 }, { 3, 19.6 } }, true);
        poly(p, { { 12, 9.6 }, { 12, 13.8 } });
        dot(s.fill, 12, 16.6, 1.15);
        break;
    case Glyph::Info:
        circle(p, 12, 12, 9);
        poly(p, { { 12, 11 }, { 12, 16.5 } });
        dot(s.fill, 12, 7.8, 1.15);
        break;
    case Glyph::Package:
        poly(p, { { 12, 3 }, { 20, 7.3 }, { 20, 16.7 }, { 12, 21 }, { 4, 16.7 }, { 4, 7.3 } }, true);
        poly(p, { { 4, 7.3 }, { 12, 11.8 }, { 20, 7.3 } });
        poly(p, { { 12, 11.8 }, { 12, 21 } });
        poly(p, { { 8, 5.2 }, { 16, 9.6 } });
        break;
    case Glyph::Folder:
        poly(p, { { 3, 6.5 }, { 3, 18.5 }, { 21, 18.5 }, { 21, 8.8 }, { 11.6, 8.8 }, { 9.6, 5.5 }, { 4, 5.5 } }, true);
        break;
    case Glyph::Shield:
        p.moveTo(12, 3);
        p.lineTo(19.5, 5.8);
        p.lineTo(19.5, 11.5);
        p.cubicTo(19.5, 16, 16.2, 19.3, 12, 21);
        p.cubicTo(7.8, 19.3, 4.5, 16, 4.5, 11.5);
        p.lineTo(4.5, 5.8);
        p.closeSubpath();
        poly(p, { { 8.8, 12 }, { 11.2, 14.4 }, { 15.4, 9.8 } });
        break;
    case Glyph::Clock:
        circle(p, 12, 12, 9);
        poly(p, { { 12, 7 }, { 12, 12 }, { 15.5, 14 } });
        break;
    case Glyph::Activity:
        poly(p, { { 3, 12 }, { 7, 12 }, { 9.8, 5 }, { 14.2, 19 }, { 17, 12 }, { 21, 12 } });
        break;
    case Glyph::Window:
        p.addRect(QRectF(3.5, 4.5, 17, 15));
        poly(p, { { 3.5, 9 }, { 20.5, 9 } });
        dot(s.fill, 6.4, 6.8, 0.85);
        dot(s.fill, 9.0, 6.8, 0.85);
        break;
    case Glyph::Power:
        arc(p, 12, 13, 8, 120, 300); // open at the top
        poly(p, { { 12, 3 }, { 12, 12 } });
        break;
    case Glyph::Details:
        poly(p, { { 9, 6.5 }, { 20, 6.5 } });
        poly(p, { { 9, 12 }, { 20, 12 } });
        poly(p, { { 9, 17.5 }, { 20, 17.5 } });
        dot(s.fill, 4.8, 6.5, 1.15);
        dot(s.fill, 4.8, 12, 1.15);
        dot(s.fill, 4.8, 17.5, 1.15);
        break;
    case Glyph::Computer:
        p.addRect(QRectF(3, 4, 18, 12.5));
        poly(p, { { 12, 16.5 }, { 12, 20 } });
        poly(p, { { 8, 20 }, { 16, 20 } });
        break;
    case Glyph::Overview:
        p.addRect(QRectF(4, 4, 6.5, 6.5));
        p.addRect(QRectF(13.5, 4, 6.5, 6.5));
        p.addRect(QRectF(4, 13.5, 6.5, 6.5));
        p.addRect(QRectF(13.5, 13.5, 6.5, 6.5));
        break;
    case Glyph::Rollout:
        poly(p, { { 4, 7 }, { 10, 7 } });
        poly(p, { { 4, 12 }, { 15, 12 } });
        poly(p, { { 4, 17 }, { 20, 17 } });
        poly(p, { { 16.5, 8.5 }, { 20, 12 }, { 16.5, 15.5 } });
        break;
    case Glyph::Settings:
        poly(p, { { 4, 8 }, { 20, 8 } });
        poly(p, { { 4, 16 }, { 20, 16 } });
        p.addEllipse(QPointF(9, 8), 2.4, 2.4);
        p.addEllipse(QPointF(15, 16), 2.4, 2.4);
        break;
    case Glyph::More:
        for (const qreal x : { 5.5, 12.0, 18.5 })
        {
            dot(s.fill, x, 12, 1.6);
        }

        break;
    case Glyph::Down:
        poly(p, { { 7, 10 }, { 12, 15 }, { 17, 10 } });
        break;
    case Glyph::Search:
        circle(p, 10.5, 10.5, 6);
        poly(p, { { 15, 15 }, { 20, 20 } });
        break;
    case Glyph::Copy:
        p.addRect(QRectF(8.5, 8.5, 11.5, 11.5));
        poly(p, { { 15.5, 5 }, { 15.5, 4 }, { 4, 4 }, { 4, 15.5 }, { 5, 15.5 } });
        break;
    case Glyph::Tick:
        poly(p, { { 5, 12.5 }, { 10, 17.5 }, { 19, 7.5 } });
        break;
    case Glyph::Add:
        poly(p, { { 12, 5.5 }, { 12, 18.5 } });
        poly(p, { { 5.5, 12 }, { 18.5, 12 } });
        break;
    case Glyph::Lock:
        p.moveTo(8, 11);
        p.lineTo(8, 7.5);
        p.cubicTo(8, 2.2, 16, 2.2, 16, 7.5);
        p.lineTo(16, 11);
        poly(p, { { 5.5, 11 }, { 18.5, 11 }, { 18.5, 20 }, { 5.5, 20 } }, true);
        break;
    case Glyph::Person:
        circle(p, 12, 8, 4);
        poly(p, { { 4.5, 20 }, { 4.5, 16 }, { 19.5, 16 }, { 19.5, 20 } });
        break;
    }

    return s;
}

} // namespace updraft::ui_style
