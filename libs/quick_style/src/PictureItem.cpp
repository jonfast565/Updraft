#include "updraft/quick_style/PictureItem.h"

#include <QPainter>

#include <algorithm>

namespace updraft::quick_style
{

void PictureItem::setImage(const QImage& i)
{
    if (i.cacheKey() == m_image.cacheKey())
    {
        return;
    }

    m_image = i;
    update();
    emit changed();
}

void PictureItem::paint(QPainter* p)
{
    if (m_image.isNull())
    {
        return;
    }

    const qreal side = std::min(width(), height());

    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->drawImage(QRectF((width() - side) / 2, (height() - side) / 2, side, side), m_image);
}

} // namespace updraft::quick_style
