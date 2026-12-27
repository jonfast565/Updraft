// +--------------------------------------------------------------------------------------------------+
// | File:        TrayMenu.h                                                                          |
// | Description: Any click on a tray icon opens its menu.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QMenu>
#include <QSystemTrayIcon>

#include <functional>

namespace updraft::ui_style
{

// Any click on a tray icon opens its menu. A Mac opens it by itself and reports a left click while it does; a window
// brought up at that moment gets in the menu's way. Only on Wayland, where a menu can't be put there, a click opens the
// window.
class UPDRAFT_UI_STYLE_EXPORT TrayMenu
{
public:
    enum class Answer
    {
        Nothing,
        Menu,
        Window
    };
    static Answer answer(QSystemTrayIcon::ActivationReason reason,
                         const QString& platform); // platform: QGuiApplication::platformName()
    static void attach(QSystemTrayIcon* tray, QMenu* menu, std::function<void()> openWindow);
};

} // namespace updraft::ui_style
