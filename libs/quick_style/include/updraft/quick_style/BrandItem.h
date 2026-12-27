// +--------------------------------------------------------------------------------------------------+
// | File:        BrandItem.h                                                                         |
// | Description: The mark of the app.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QColor>
#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>
#include <QPainter>
#include <QQuickItem>

namespace updraft::quick_style
{

// The mark of the app.
class UPDRAFT_QUICK_STYLE_EXPORT BrandItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(UBrand)
    Q_PROPERTY(bool fleet MEMBER m_fleet NOTIFY changed FINAL) // the console's: teal, over three machines
public:
    explicit BrandItem(QQuickItem* parent = nullptr)
        : QQuickPaintedItem(parent)
    {
        setImplicitSize(32, 32);
    }

    void paint(QPainter* p) override;
signals:
    void changed();

private:
    bool m_fleet = false;
};

} // namespace updraft::quick_style
