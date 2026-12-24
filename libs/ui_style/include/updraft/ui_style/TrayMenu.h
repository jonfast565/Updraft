#pragma once
#include "updraft/ui_style/Export.h"

#include <QMenu>
#include <QSystemTrayIcon>

#include <functional>

namespace updraft::ui_style {

// Any click on a tray icon opens its menu, on every system. A Mac opens it by itself, and says that it was clicked while
// the menu is opening: a window brought up at that moment takes the focus and the menu is gone before it is seen.
class UPDRAFT_UI_STYLE_EXPORT TrayMenu {
public:
    enum class Answer { Nothing, Menu, Window };
    static Answer answer(QSystemTrayIcon::ActivationReason reason, const QString &platform);   // platform: QGuiApplication::platformName()
    static void attach(QSystemTrayIcon *tray, QMenu *menu, std::function<void()> openWindow);
};

} // namespace updraft::ui_style
