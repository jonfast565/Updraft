// +--------------------------------------------------------------------------------------------------+
// | File:        PictureItem.h                                                                       |
// | Description: A picture that is in memory only, as large as fits.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QQuickPaintedItem>
#include <QImage>
#include <QtQml/qqmlregistration.h>
#include <QPainter>
#include <QQuickItem>

namespace updraft::fleet_ui
{

// A picture that is in memory only, as large as fits.
class UPDRAFT_FLEET_UI_EXPORT PictureItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Picture)
    Q_PROPERTY(QImage image MEMBER m_image NOTIFY changed FINAL)
public:
    explicit PictureItem(QQuickItem* parent = nullptr);
    void paint(QPainter* p) override;
signals:
    void changed();

private:
    QImage m_image;
};

} // namespace updraft::fleet_ui
