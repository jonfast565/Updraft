// +--------------------------------------------------------------------------------------------------+
// | File:        NotificationSink.h                                                                  |
// | Description: Where notifications are shown.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Notification.h"

#include <QObject>
#include <QString>

namespace updraft::notify
{

// Where notifications are shown. The system tray implements it for real; tests use a recording sink.
class UPDRAFT_UI_STYLE_EXPORT NotificationSink : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    virtual void show(const Notification& n) = 0;
signals:
    void clicked(const QString& action);
};

} // namespace updraft::notify
