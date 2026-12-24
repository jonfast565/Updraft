#include "updraft/quick_style/Items.h"

#include <QPainter>

#include <algorithm>

namespace updraft::quick_style {

IconItem::IconItem(QQuickItem *parent) : QQuickPaintedItem(parent) { setImplicitSize(18, 18); }

void IconItem::setName(Name n)
{
    if (n == m_name) return;
    m_name = n;
    update();
    emit changed();
}

void IconItem::setColor(const QColor &c)
{
    if (c == m_color) return;
    m_color = c;
    update();
    emit changed();
}

void IconItem::paint(QPainter *p)
{
    if (m_name == None) return;
    const int side = int(std::min(width(), height()));
    const qreal dpr = p->device()->devicePixelRatioF() * p->transform().m11();
    p->drawPixmap(QRectF(0, 0, side, side), ui_style::glyphPixmap(ui_style::Glyph(m_name), side, m_color, dpr), QRectF(0, 0, side * dpr, side * dpr));
}

void BrandItem::paint(QPainter *p)
{
    const int side = int(std::min(width(), height()));
    const qreal dpr = p->device()->devicePixelRatioF() * p->transform().m11();
    p->drawPixmap(QRectF(0, 0, side, side), ui_style::brandMark(side, dpr), QRectF(0, 0, side * dpr, side * dpr));
}

RingItem::RingItem(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setImplicitSize(18, 18);
}

void RingItem::setValue(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    if (v == m_value) return;
    m_value = v;
    update();
    emit changed();
}

void RingItem::setColor(const QColor &c)
{
    if (c == m_color) return;
    m_color = c;
    update();
    emit changed();
}

void RingItem::setTrack(const QColor &c)
{
    if (c == m_track) return;
    m_track = c;
    update();
    emit changed();
}

void RingItem::paint(QPainter *p)
{
    const qreal side = std::min(width(), height()), pen = std::max(2.0, side / 8);
    const QRectF box(pen / 2, pen / 2, side - pen, side - pen);
    p->setPen(QPen(m_track, pen));
    p->drawEllipse(box);
    p->setPen(QPen(m_color, pen, Qt::SolidLine, Qt::RoundCap));
    if (m_value > 0) p->drawArc(box, 90 * 16, -int(m_value * 360 * 16));
}

LiftItem::LiftItem(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    setImplicitSize(320, 96);
}

void LiftItem::setRise(int r)
{
    r = std::clamp(r, -1, 1);
    if (r == m_rise) return;
    m_rise = r;
    update();
    emit changed();
}

void LiftItem::setValue(double v)
{
    v = v < 0 ? -1 : std::min(v, 1.0);
    if (v == m_value) return;
    m_value = v;
    update();
    emit changed();
}

void LiftItem::setColor(const QColor &c)
{
    if (c == m_color) return;
    m_color = c;
    update();
    emit changed();
}

void LiftItem::setTrack(const QColor &c)
{
    if (c == m_track) return;
    m_track = c;
    update();
    emit changed();
}

QPainterPath LiftItem::current(double shift) const
{
    const qreal left = 10, right = width() - 10, middle = height() / 2 + shift, climb = m_rise * (height() / 2 - 22);
    QPainterPath path(QPointF(left, middle + climb));
    path.cubicTo(QPointF(left + (right - left) * 0.45, middle + climb), QPointF(left + (right - left) * 0.5, middle - climb), QPointF(right, middle - climb));
    return path;
}

void LiftItem::paint(QPainter *p)
{
    const auto draw = [p](const QPainterPath &path, const QColor &c, qreal w) { p->strokePath(path, QPen(c, w, Qt::SolidLine, Qt::RoundCap)); };
    QColor thin = m_track;
    thin.setAlphaF(thin.alphaF() * 0.6f);
    draw(current(-11), thin, 2);
    draw(current(11), thin, 2);
    const QPainterPath way = current(0);
    draw(way, m_track, 5);

    const qreal done = m_value;
    if (done > 0) {   // the part that is behind us, as short lines: a path cannot be cut
        const int steps = 96;
        QPainterPath part(way.pointAtPercent(0));
        for (int i = 1; i <= int(steps * done); ++i) part.lineTo(way.pointAtPercent(double(i) / steps));
        part.lineTo(way.pointAtPercent(done));
        draw(part, m_color, 5);
    }
    p->setPen(Qt::NoPen);
    p->setBrush(m_color);
    if (m_rise != 0) p->drawEllipse(way.pointAtPercent(0), 5, 5);
    p->drawEllipse(way.pointAtPercent(done < 0 ? 1 : done), 8, 8);
}

} // namespace updraft::quick_style
