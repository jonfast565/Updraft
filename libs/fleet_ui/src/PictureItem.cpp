#include "updraft/fleet_ui/PictureItem.h"

#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/fleet_forms/SureQuestion.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QPainter>

namespace updraft::fleet_ui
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
    if (m_image.isNull())
    {
        return;
    }

    const QSizeF fits = QSizeF(m_image.size()).scaled(size(), Qt::KeepAspectRatio);

    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->drawImage(QRectF(QPointF((width() - fits.width()) / 2, 0), fits), m_image);
}

} // namespace updraft::fleet_ui
