#include "updraft/quick_style/IconItem.h"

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

} // namespace updraft::quick_style
