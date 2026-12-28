#include "updraft/ui_style/Icons.h"

#include "GlyphEngine.h"
#include "Shape.h"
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

namespace
{

const QColor kBrandA(0x3b, 0x82, 0xf6); // blue-500
const QColor kBrandB(0x63, 0x66, 0xf1); // indigo-500

// The arrow and air currents of the mark, white, in a 64×64 box.
void paintMarkGlyph(QPainter& p, qreal k, const QColor& ink)
{
    p.save();
    p.scale(k, k);
    p.setPen(QPen(ink, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(32, 40), QPointF(32, 15));
    p.drawPolyline(QPolygonF{ { 21, 26 }, { 32, 15 }, { 43, 26 } });

    QColor soft = ink;

    soft.setAlphaF(ink.alphaF() * 0.75);
    p.setPen(QPen(soft, 4.2, Qt::SolidLine, Qt::RoundCap));

    QPainterPath air;

    air.moveTo(16, 47);
    air.cubicTo(22, 43, 26, 51, 32, 47);
    air.cubicTo(38, 43, 42, 51, 48, 47);
    p.drawPath(air);
    p.restore();
}

}

QIcon icon(Glyph g, const QColor& color)
{
    return QIcon(new GlyphEngine(g, color));
}

QPixmap glyphPixmap(Glyph g, int px, const QColor& color, qreal dpr)
{
    QPixmap pm(QSize(px, px) * dpr);

    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);

    Shape::paintGlyph(painter, g, QRectF(0, 0, px, px), color);
    return pm;
}

namespace
{

const QColor kFleetA(0x14, 0xb8, 0xa6); // teal-500
const QColor kFleetB(0x04, 0x78, 0x57); // emerald-700

// The fleet mark swaps the air currents for three linked nodes: one up arrow over a group of machines.
void paintFleetGlyph(QPainter& p, qreal k, const QColor& ink)
{
    p.save();
    p.scale(k, k);
    p.setPen(QPen(ink, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(32, 38), QPointF(32, 13));
    p.drawPolyline(QPolygonF{ { 21, 24 }, { 32, 13 }, { 43, 24 } });

    QColor soft = ink;

    soft.setAlphaF(ink.alphaF() * 0.8);
    p.setPen(QPen(soft, 3.2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(19, 49), QPointF(45, 49));
    p.setPen(Qt::NoPen);
    p.setBrush(ink);

    for (qreal x : { 19.0, 32.0, 45.0 })
    {
        p.drawEllipse(QPointF(x, 49), 4.6, 4.6);
    }

    p.restore();
}

const QColor kPackagerA(0xf5, 0x9e, 0x0b); // amber-500
const QColor kPackagerB(0xc2, 0x41, 0x0c); // orange-700

// The packager's mark: the up arrow leaving an open box.
void paintPackagerGlyph(QPainter& p, qreal k, const QColor& ink)
{
    p.save();
    p.scale(k, k);
    p.setPen(QPen(ink, 5.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(32, 38), QPointF(32, 13));
    p.drawPolyline(QPolygonF{ { 21, 24 }, { 32, 13 }, { 43, 24 } });

    QColor soft = ink;

    soft.setAlphaF(ink.alphaF() * 0.8);
    p.setPen(QPen(soft, 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF{ { 16, 36 }, { 16, 50 }, { 48, 50 }, { 48, 36 } });
    p.restore();
}

const QColor kIdeA(0xa8, 0x55, 0xf7); // purple-500
const QColor kIdeB(0x6d, 0x28, 0xd9); // violet-700

// The IDE's mark: the up arrow between angle brackets.
void paintIdeGlyph(QPainter& p, qreal k, const QColor& ink)
{
    p.save();
    p.scale(k, k);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink, 5.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(QPointF(32, 46), QPointF(32, 20));
    p.drawPolyline(QPolygonF{ { 25, 27 }, { 32, 20 }, { 39, 27 } });

    QColor soft = ink;

    soft.setAlphaF(ink.alphaF() * 0.8);
    p.setPen(QPen(soft, 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF{ { 19, 22 }, { 10, 33 }, { 19, 44 } });
    p.drawPolyline(QPolygonF{ { 45, 22 }, { 54, 33 }, { 45, 44 } });
    p.restore();
}

QPixmap paintTile(int px, qreal dpr, const QColor& a, const QColor& b, void (*glyph)(QPainter&, qreal, const QColor&))
{
    QPixmap pm(QSize(px, px) * dpr);

    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);

    painter.setRenderHint(QPainter::Antialiasing);

    const qreal k = px / 64.0;
    const QRectF box(2 * k, 2 * k, 60 * k, 60 * k);
    QLinearGradient bg(box.topLeft(), box.bottomRight());

    bg.setColorAt(0, a);
    bg.setColorAt(1, b);
    painter.setPen(Qt::NoPen);
    painter.setBrush(bg);
    painter.drawRoundedRect(box, 14 * k, 14 * k);

    // soft top light, as on a glass tile
    QLinearGradient shine(box.topLeft(), QPointF(box.left(), box.center().y()));

    shine.setColorAt(0, QColor(255, 255, 255, 60));
    shine.setColorAt(1, QColor(255, 255, 255, 0));
    painter.setBrush(shine);
    painter.drawRoundedRect(box, 14 * k, 14 * k);
    glyph(painter, k, Qt::white);
    return pm;
}

}

QPixmap brandMark(int px, qreal dpr)
{
    return paintTile(px, dpr, kBrandA, kBrandB, paintMarkGlyph);
}

QPixmap fleetMark(int px, qreal dpr)
{
    return paintTile(px, dpr, kFleetA, kFleetB, paintFleetGlyph);
}

QPixmap packagerMark(int px, qreal dpr)
{
    return paintTile(px, dpr, kPackagerA, kPackagerB, paintPackagerGlyph);
}

QPixmap ideMark(int px, qreal dpr)
{
    return paintTile(px, dpr, kIdeA, kIdeB, paintIdeGlyph);
}

QIcon brandIcon()
{
    QIcon currentIcon;

    for (int s : { 16, 24, 32, 48, 64, 128, 256 })
    {
        currentIcon.addPixmap(brandMark(s));
    }

    return currentIcon;
}

QIcon fleetIcon()
{
    QIcon currentIcon;

    for (int s : { 16, 24, 32, 48, 64, 128, 256 })
    {
        currentIcon.addPixmap(fleetMark(s));
    }

    return currentIcon;
}

QIcon packagerIcon()
{
    QIcon currentIcon;

    for (int s : { 16, 24, 32, 48, 64, 128, 256 })
    {
        currentIcon.addPixmap(packagerMark(s));
    }

    return currentIcon;
}

QIcon ideIcon()
{
    QIcon currentIcon;

    for (int s : { 16, 24, 32, 48, 64, 128, 256 })
    {
        currentIcon.addPixmap(ideMark(s));
    }

    return currentIcon;
}

QPixmap installerMark(int px, qreal dpr, const QColor& base)
{
    QPixmap pm(QSize(px, px) * dpr);

    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter painter(&pm);

    painter.setRenderHint(QPainter::Antialiasing);

    const qreal k = px / 64.0;
    const QRectF box(2 * k, 2 * k, 60 * k, 60 * k);
    QLinearGradient bg(box.topLeft(), box.bottomRight());

    bg.setColorAt(0, base.isValid() ? base.lighter(118) : QColor(0x64, 0x74, 0x8b)); // slate-500
    bg.setColorAt(1, base.isValid() ? base.darker(135) : QColor(0x33, 0x41, 0x55));  // slate-700
    painter.setPen(Qt::NoPen);
    painter.setBrush(bg);
    painter.drawRoundedRect(box, 14 * k, 14 * k);
    Shape::paintGlyph(painter, Glyph::Package, box.adjusted(13 * k, 13 * k, -13 * k, -13 * k), Qt::white);
    return pm;
}

QIcon installerIcon()
{
    QIcon currentIcon;

    for (int s : { 16, 24, 32, 48, 64, 128, 256 })
    {
        currentIcon.addPixmap(installerMark(s));
    }

    return currentIcon;
}

} // namespace updraft::ui_style
