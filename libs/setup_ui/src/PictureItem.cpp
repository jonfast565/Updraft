#include "updraft/setup_ui/PictureItem.h"

#include <QPainter>

namespace updraft::setup_ui
{

PictureItem::PictureItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    const auto onChanged = [this]
    {
        update();
    };

    connect(this, &PictureItem::changed, this, onChanged);
}

void PictureItem::paint(QPainter* p)
{
    const QImage image = !m_wizard ? QImage() : m_side ? m_wizard->art() : m_wizard->icon();

    if (image.isNull())
    {
        return;
    }

    const QSizeF fit =
        QSizeF(image.size()).scaled(size(), m_side ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);

    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->drawImage(QRectF(QPointF((width() - fit.width()) / 2, (height() - fit.height()) / 2), fit), image);
}

} // namespace updraft::setup_ui
