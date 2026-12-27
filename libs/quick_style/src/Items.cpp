#include "updraft/quick_style/Items.h"

#include <QPainter>

#include <algorithm>

namespace updraft::quick_style
{

IconItem::IconItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setImplicitSize(18, 18);
}

void IconItem::setName(Name n)
{
    if (n == m_name)
    {
        return;
    }

    m_name = n;
    update();
    emit changed();
}

void IconItem::setColor(const QColor& c)
{
    if (c == m_color)
    {
        return;
    }

    m_color = c;
    update();
    emit changed();
}

void IconItem::paint(QPainter* p)
{
    if (m_name == None)
    {
        return;
    }

    const int side = int(std::min(width(), height()));
    const qreal dpr = p->device()->devicePixelRatioF() * p->transform().m11();
    p->drawPixmap(QRectF(0, 0, side, side), ui_style::glyphPixmap(ui_style::Glyph(m_name), side, m_color, dpr),
                  QRectF(0, 0, side * dpr, side * dpr));
}

// The arrow over a line of air, as sharp as the rest of the window; the app's own icon follows its system.
void BrandItem::paint(QPainter* p)
{
    const qreal side = std::min(width(), height());
    p->fillRect(QRectF(0, 0, side, side), QColor(m_fleet ? 0x047857 : 0x2356d8));
    p->setRenderHint(QPainter::Antialiasing);
    p->scale(side / 24, side / 24);
    p->setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    p->drawLine(QPointF(12, 15), QPointF(12, 6));
    p->drawPolyline(QPolygonF{ { 7.5, 10 }, { 12, 5.5 }, { 16.5, 10 } });

    if (!m_fleet)
    {
        return p->drawLine(QPointF(6, 18.5), QPointF(18, 18.5));
    }

    for (const qreal x : { 5.0, 10.5, 16.0 })
    {
        p->fillRect(QRectF(x, 17, 3, 3), Qt::white);
    }
}

} // namespace updraft::quick_style
