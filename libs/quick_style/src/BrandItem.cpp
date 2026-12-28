#include "updraft/quick_style/BrandItem.h"

#include <QPainter>

#include <algorithm>

namespace updraft::quick_style
{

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
