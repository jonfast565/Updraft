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

} // namespace updraft::quick_style
