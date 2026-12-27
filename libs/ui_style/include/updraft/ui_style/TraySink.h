// +--------------------------------------------------------------------------------------------------+
// | File:        TraySink.h                                                                          |
// | Description: Delivers notifications through the system tray icon: native banners on macOS and    |
// |              Windows, D-Bus on Linux.                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationSink.h"

#include <QSystemTrayIcon>

namespace updraft::ui_style
{

// Delivers notifications through the system tray icon: native banners on macOS and Windows, D-Bus on Linux. Without a
// visible tray icon there is nowhere to show them, and they are dropped (callers keep their in-window banners).
class UPDRAFT_UI_STYLE_EXPORT TraySink : public notify::NotificationSink
{
    Q_OBJECT
public:
    explicit TraySink(QSystemTrayIcon* tray, QObject* parent = nullptr);
    void show(const notify::Notification& n) override;

private:
    QSystemTrayIcon* m_tray;
    QString m_lastAction;
};

} // namespace updraft::ui_style
