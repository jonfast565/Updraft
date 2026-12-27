// +--------------------------------------------------------------------------------------------------+
// | File:        PictureItem.h                                                                       |
// | Description: A picture of the publisher's: the whole icon, or the side image cut to fill the     |
// |              item.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/setup_ui/Export.h"
#include "updraft/setup_ui/SetupWizard.h"

#include <QQuickPaintedItem>
#include <QtQml/qqmlregistration.h>

namespace updraft::setup_ui
{

// A picture of the publisher's: the whole icon, or the side image cut to fill the item.
class UPDRAFT_SETUP_UI_EXPORT PictureItem : public QQuickPaintedItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SetupPicture)
    Q_PROPERTY(updraft::setup_ui::SetupWizard* wizard MEMBER m_wizard NOTIFY changed FINAL REQUIRED)
    Q_PROPERTY(bool side MEMBER m_side NOTIFY changed FINAL)
public:
    explicit PictureItem(QQuickItem* parent = nullptr);
    void paint(QPainter* p) override;

signals:
    void changed();

private:
    SetupWizard* m_wizard = nullptr;
    bool m_side = false;
};

} // namespace updraft::setup_ui
