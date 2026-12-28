// +--------------------------------------------------------------------------------------------------+
// | File:        Shape.h                                                                             |
// | Description: Stroked outline and filled dots of a glyph, on a 24×24 grid.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Icons.h"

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

// Stroked outline and filled dots of a glyph, on a 24×24 grid.
struct Shape
{
    static void paintGlyph(QPainter& painter, Glyph g, const QRectF& rect, const QColor& color);

    // An arc around (cx, cy) with radius r from `start` degrees (counter-clockwise from 3 o'clock) sweeping `sweep`.
    static void arc(QPainterPath& p, qreal cx, qreal cy, qreal r, qreal start, qreal sweep)
    {
        const QRectF box(cx - r, cy - r, 2 * r, 2 * r);

        p.arcMoveTo(box, start);
        p.arcTo(box, start, sweep);
    }

    static QPointF onCircle(qreal cx, qreal cy, qreal r, qreal deg)
    {
        const qreal toRadians = qDegreesToRadians(deg);

        return { cx + r * std::cos(toRadians), cy - r * std::sin(toRadians) };
    }

    static void poly(QPainterPath& p, std::initializer_list<QPointF> pts, bool close = false);

    static void circle(QPainterPath& p, qreal cx, qreal cy, qreal r) { p.addEllipse(QPointF(cx, cy), r, r); }

    static void dot(QPainterPath& p, qreal x, qreal y, qreal r) { p.addRect(QRectF(x - r, y - r, 2 * r, 2 * r)); }

    // Arrow head at the end of an arc: two short strokes from `tip`, along and across the tangent.
    static void arcHead(QPainterPath& p, qreal cx, qreal cy, qreal r, qreal deg, bool ccw);

    static Shape shapeFor(Glyph g);

    QPainterPath stroke;
    QPainterPath fill;
};

} // namespace updraft::ui_style
