// +--------------------------------------------------------------------------------------------------+
// | File:        PictureItem.h                                                                       |
// | Description: One of them, as large as fits.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QByteArray>
#include <QCache>
#include <QImage>
#include <QObject>
#include <QQuickPaintedItem>
#include <QSet>
#include <QtQml/qqmlregistration.h>
#include <QPainter>
#include <QQuickItem>

namespace updraft::quick_style
{

// One of them, as large as fits.
class UPDRAFT_QUICK_STYLE_EXPORT PictureItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(UPicture)
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY changed FINAL)
    Q_PROPERTY(bool empty READ empty NOTIFY changed FINAL)
public:
    explicit PictureItem(QQuickItem* parent = nullptr)
        : QQuickPaintedItem(parent)
    {
        setImplicitSize(32, 32);
    }

    QImage image() const { return m_image; }

    void setImage(const QImage& i);

    bool empty() const { return m_image.isNull(); }

    void paint(QPainter* p) override;
signals:
    void changed();

private:
    QImage m_image;
};

} // namespace updraft::quick_style
