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

#include <algorithm>
#include <cmath>

namespace updraft::ui_style
{

void Shape::paintGlyph(QPainter& painter, Glyph g, const QRectF& rect, const QColor& color)
{
    const Shape shape = shapeFor(g);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    const qreal k = std::min(rect.width(), rect.height()) / 24.0;

    painter.translate(rect.center() - QPointF(12 * k, 12 * k));
    painter.scale(k, k);

    // a little heavier when small, so 16 px icons do not look faint
    const qreal w = k < 0.8 ? 2.0 : 1.75;

    painter.setPen(QPen(color, w, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(shape.stroke);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPath(shape.fill);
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
    const qreal toRadians = qDegreesToRadians(deg);

    // tangent in the direction of travel (screen coordinates: y down)
    const QPointF qPointF =
        ccw ? QPointF(-std::sin(toRadians), -std::cos(toRadians)) : QPointF(std::sin(toRadians), std::cos(toRadians));
    const QPointF n(std::cos(toRadians), -std::sin(toRadians)); // outward normal
    const qreal L = 4.2;

    p.moveTo(tip - qPointF * L + n * L * 0.15);
    p.lineTo(tip);
    p.lineTo(tip - qPointF * L * 0.15 - n * L);
}

Shape Shape::shapeFor(Glyph g)
{
    Shape shape;

    QPainterPath& path = shape.stroke;
    switch (g)
    {
    case Glyph::Update:
        poly(path, { { 12, 3.5 }, { 12, 14.5 } });
        poly(path, { { 7.5, 10 }, { 12, 14.5 }, { 16.5, 10 } });
        poly(path, { { 4, 14.5 }, { 4, 19.8 }, { 20, 19.8 }, { 20, 14.5 } });
        break;
    case Glyph::Rollback:
        arc(path, 12, 12.5, 7.5, 150, -290);
        arcHead(path, 12, 12.5, 7.5, 150, true);
        break;
    case Glyph::Refresh: // the rollback arrow, mirrored: clockwise
        arc(path, 12, 12.5, 7.5, 150, -290);
        arcHead(path, 12, 12.5, 7.5, 150, true);
        path = QTransform(-1, 0, 0, 1, 24, 0).map(path);
        break;
    case Glyph::Channel:
        circle(path, 6.5, 5.5, 2.2);
        circle(path, 6.5, 18.5, 2.2);
        circle(path, 17.5, 7.5, 2.2);
        poly(path, { { 6.5, 7.7 }, { 6.5, 16.3 } });
        path.moveTo(17.5, 9.7);
        path.cubicTo(17.5, 14, 6.5, 12, 6.5, 16.3);
        break;
    case Glyph::Pause:
        poly(path, { { 9, 6 }, { 9, 18 } });
        poly(path, { { 15, 6 }, { 15, 18 } });
        break;
    case Glyph::Play:
        poly(path, { { 8, 5.5 }, { 18.5, 12 }, { 8, 18.5 } }, true);
        break;
    case Glyph::Cancel:
        poly(path, { { 7, 7 }, { 17, 17 } });
        poly(path, { { 17, 7 }, { 7, 17 } });
        break;
    case Glyph::Check:
        circle(path, 12, 12, 9);
        poly(path, { { 8, 12.3 }, { 10.9, 15.2 }, { 16.2, 9.4 } });
        break;
    case Glyph::Alert:
        poly(path, { { 12, 3.8 }, { 21, 19.6 }, { 3, 19.6 } }, true);
        poly(path, { { 12, 9.6 }, { 12, 13.8 } });
        dot(shape.fill, 12, 16.6, 1.15);
        break;
    case Glyph::Info:
        circle(path, 12, 12, 9);
        poly(path, { { 12, 11 }, { 12, 16.5 } });
        dot(shape.fill, 12, 7.8, 1.15);
        break;
    case Glyph::Package:
        poly(path, { { 12, 3 }, { 20, 7.3 }, { 20, 16.7 }, { 12, 21 }, { 4, 16.7 }, { 4, 7.3 } }, true);
        poly(path, { { 4, 7.3 }, { 12, 11.8 }, { 20, 7.3 } });
        poly(path, { { 12, 11.8 }, { 12, 21 } });
        poly(path, { { 8, 5.2 }, { 16, 9.6 } });
        break;
    case Glyph::Folder:
        poly(path, { { 3, 6.5 }, { 3, 18.5 }, { 21, 18.5 }, { 21, 8.8 }, { 11.6, 8.8 }, { 9.6, 5.5 }, { 4, 5.5 } },
             true);
        break;
    case Glyph::Shield:
        path.moveTo(12, 3);
        path.lineTo(19.5, 5.8);
        path.lineTo(19.5, 11.5);
        path.cubicTo(19.5, 16, 16.2, 19.3, 12, 21);
        path.cubicTo(7.8, 19.3, 4.5, 16, 4.5, 11.5);
        path.lineTo(4.5, 5.8);
        path.closeSubpath();
        poly(path, { { 8.8, 12 }, { 11.2, 14.4 }, { 15.4, 9.8 } });
        break;
    case Glyph::Clock:
        circle(path, 12, 12, 9);
        poly(path, { { 12, 7 }, { 12, 12 }, { 15.5, 14 } });
        break;
    case Glyph::Activity:
        poly(path, { { 3, 12 }, { 7, 12 }, { 9.8, 5 }, { 14.2, 19 }, { 17, 12 }, { 21, 12 } });
        break;
    case Glyph::Window:
        path.addRect(QRectF(3.5, 4.5, 17, 15));
        poly(path, { { 3.5, 9 }, { 20.5, 9 } });
        dot(shape.fill, 6.4, 6.8, 0.85);
        dot(shape.fill, 9.0, 6.8, 0.85);
        break;
    case Glyph::Power:
        arc(path, 12, 13, 8, 120, 300); // open at the top
        poly(path, { { 12, 3 }, { 12, 12 } });
        break;
    case Glyph::Details:
        poly(path, { { 9, 6.5 }, { 20, 6.5 } });
        poly(path, { { 9, 12 }, { 20, 12 } });
        poly(path, { { 9, 17.5 }, { 20, 17.5 } });
        dot(shape.fill, 4.8, 6.5, 1.15);
        dot(shape.fill, 4.8, 12, 1.15);
        dot(shape.fill, 4.8, 17.5, 1.15);
        break;
    case Glyph::Computer:
        path.addRect(QRectF(3, 4, 18, 12.5));
        poly(path, { { 12, 16.5 }, { 12, 20 } });
        poly(path, { { 8, 20 }, { 16, 20 } });
        break;
    case Glyph::Overview:
        path.addRect(QRectF(4, 4, 6.5, 6.5));
        path.addRect(QRectF(13.5, 4, 6.5, 6.5));
        path.addRect(QRectF(4, 13.5, 6.5, 6.5));
        path.addRect(QRectF(13.5, 13.5, 6.5, 6.5));
        break;
    case Glyph::Rollout:
        poly(path, { { 4, 7 }, { 10, 7 } });
        poly(path, { { 4, 12 }, { 15, 12 } });
        poly(path, { { 4, 17 }, { 20, 17 } });
        poly(path, { { 16.5, 8.5 }, { 20, 12 }, { 16.5, 15.5 } });
        break;
    case Glyph::Settings:
        poly(path, { { 4, 8 }, { 20, 8 } });
        poly(path, { { 4, 16 }, { 20, 16 } });
        path.addEllipse(QPointF(9, 8), 2.4, 2.4);
        path.addEllipse(QPointF(15, 16), 2.4, 2.4);
        break;
    case Glyph::More:
        for (const qreal x : { 5.5, 12.0, 18.5 })
        {
            dot(shape.fill, x, 12, 1.6);
        }

        break;
    case Glyph::Down:
        poly(path, { { 7, 10 }, { 12, 15 }, { 17, 10 } });
        break;
    case Glyph::Back:
        poly(path, { { 14, 7 }, { 9, 12 }, { 14, 17 } });
        break;
    case Glyph::Forward:
        poly(path, { { 10, 7 }, { 15, 12 }, { 10, 17 } });
        break;
    case Glyph::Help:
        circle(path, 12, 12, 9);
        path.moveTo(9.4, 9.8);
        path.cubicTo(9.4, 6.2, 14.8, 6.2, 14.8, 9.6);
        path.cubicTo(14.8, 11.8, 12, 11.8, 12, 14);
        dot(shape.fill, 12, 16.8, 1.15);
        break;
    case Glyph::Terminal:
        path.addRect(QRectF(3, 4.5, 18, 15));
        poly(path, { { 7, 9 }, { 10, 12 }, { 7, 15 } });
        poly(path, { { 12, 15 }, { 17, 15 } });
        break;
    case Glyph::Screen:
        path.addRect(QRectF(3, 4, 18, 12.5));
        poly(path, { { 8, 20 }, { 16, 20 } });
        poly(shape.fill, { { 9.5, 6.5 }, { 9.5, 14 }, { 11.5, 12.2 }, { 15, 12 } }, true);
        break;
    case Glyph::Script:
        poly(path, { { 5.5, 3.5 }, { 14.5, 3.5 }, { 18.5, 7.5 }, { 18.5, 20.5 }, { 5.5, 20.5 } }, true);
        poly(path, { { 8.5, 11 }, { 15.5, 11 } });
        poly(path, { { 8.5, 15 }, { 15.5, 15 } });
        break;
    case Glyph::Tag:
        poly(path, { { 4, 4 }, { 12, 4 }, { 20, 12 }, { 12, 20 }, { 4, 12 } }, true);
        dot(shape.fill, 8.2, 8.2, 1.4);
        break;
    case Glyph::Trash:
        poly(path, { { 4, 7 }, { 20, 7 } });
        poly(path, { { 9, 7 }, { 9, 4 }, { 15, 4 }, { 15, 7 } });
        poly(path, { { 6, 7 }, { 7, 20 }, { 17, 20 }, { 18, 7 } });
        poly(path, { { 10.5, 10.5 }, { 10.5, 16.5 } });
        poly(path, { { 13.5, 10.5 }, { 13.5, 16.5 } });
        break;
    case Glyph::Stop:
        shape.fill.addRect(QRectF(6, 6, 12, 12)); // filled: an outline looks like a box to tick
        break;
    case Glyph::Resume:
        poly(path, { { 6, 5.5 }, { 6, 18.5 } });
        poly(path, { { 10, 6 }, { 19, 12 }, { 10, 18 } }, true);
        break;
    case Glyph::Camera:
        poly(path,
             {
                 { 3.5, 7.5 },
                 { 7.5, 7.5 },
                 { 9, 4.5 },
                 { 15, 4.5 },
                 { 16.5, 7.5 },
                 { 20.5, 7.5 },
                 { 20.5, 19 },
                 { 3.5, 19 }
             },
             true);
        circle(path, 12, 13, 3.4);
        break;
    case Glyph::Picture:
        path.addRect(QRectF(3.5, 5, 17, 14));
        poly(path, { { 4, 17 }, { 9, 11.5 }, { 13, 15.5 }, { 15.5, 13 }, { 20, 17 } });
        dot(shape.fill, 15.5, 9, 1.4);
        break;
    case Glyph::Speaker:
    case Glyph::SpeakerOff:
        poly(path, { { 3.5, 9.5 }, { 7, 9.5 }, { 11.5, 5.5 }, { 11.5, 18.5 }, { 7, 14.5 }, { 3.5, 14.5 } }, true);

        if (g == Glyph::SpeakerOff)
        {
            poly(path, { { 15, 9.5 }, { 20, 14.5 } });
            poly(path, { { 20, 9.5 }, { 15, 14.5 } });
            break;
        }

        path.moveTo(14.5, 9);
        path.cubicTo(16.2, 10.6, 16.2, 13.4, 14.5, 15);
        path.moveTo(17, 6.5);
        path.cubicTo(20.6, 9.4, 20.6, 14.6, 17, 17.5);
        break;
    case Glyph::Microphone:
    case Glyph::MicrophoneOff:
        path.addRoundedRect(QRectF(9, 3.5, 6, 10.5), 3, 3);
        path.moveTo(5.5, 11.5);
        path.cubicTo(5.5, 19.5, 18.5, 19.5, 18.5, 11.5);
        poly(path, { { 12, 17.5 }, { 12, 20.5 } });
        poly(path, { { 8.5, 20.5 }, { 15.5, 20.5 } });

        if (g == Glyph::MicrophoneOff)
        {
            poly(path, { { 4, 4 }, { 20, 20 } });
        }

        break;
    case Glyph::Search:
        circle(path, 10.5, 10.5, 6);
        poly(path, { { 15, 15 }, { 20, 20 } });
        break;
    case Glyph::Copy:
        path.addRect(QRectF(8.5, 8.5, 11.5, 11.5));
        poly(path, { { 15.5, 5 }, { 15.5, 4 }, { 4, 4 }, { 4, 15.5 }, { 5, 15.5 } });
        break;
    case Glyph::Tick:
        poly(path, { { 5, 12.5 }, { 10, 17.5 }, { 19, 7.5 } });
        break;
    case Glyph::Add:
        poly(path, { { 12, 5.5 }, { 12, 18.5 } });
        poly(path, { { 5.5, 12 }, { 18.5, 12 } });
        break;
    case Glyph::Lock:
        path.moveTo(8, 11);
        path.lineTo(8, 7.5);
        path.cubicTo(8, 2.2, 16, 2.2, 16, 7.5);
        path.lineTo(16, 11);
        poly(path, { { 5.5, 11 }, { 18.5, 11 }, { 18.5, 20 }, { 5.5, 20 } }, true);
        break;
    case Glyph::Person:
        circle(path, 12, 8, 4);
        poly(path, { { 4.5, 20 }, { 4.5, 16 }, { 19.5, 16 }, { 19.5, 20 } });
        break;
    }

    return shape;
}

} // namespace updraft::ui_style
