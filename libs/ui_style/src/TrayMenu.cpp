#include "updraft/ui_style/TrayMenu.h"
#ifdef Q_OS_MACOS
#include "TrayClicksMac.h"
#endif

#include <QCursor>
#include <QGuiApplication>

namespace updraft::ui_style
{

TrayMenu::Answer TrayMenu::answer(QSystemTrayIcon::ActivationReason reason, const QString& platform)
{
    if (platform == u"cocoa")
    {
        return Answer::Nothing;
    }

    if (reason != QSystemTrayIcon::Trigger)
    {
        return Answer::Nothing; // the system opens it for a right click
    }

    return platform.startsWith(u"wayland") ? Answer::Window
                                           : Answer::Menu; // there a menu cannot be put beside another program's icon
}

void TrayMenu::attach(QSystemTrayIcon* tray, QMenu* menu, std::function<void()> openWindow)
{
    tray->setContextMenu(menu);
#ifdef Q_OS_MACOS
    TrayClicksMac::guard();
#endif

    auto onActivated = [menu, open = std::move(openWindow)](QSystemTrayIcon::ActivationReason r)
    {
        const Answer currentAnswer = answer(r, qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")
                                                   ? QGuiApplication::platformName()
                                                   : QStringLiteral("wayland")); // also for an X11 program there

        if (currentAnswer == Answer::Window)
        {
            return open();
        }

        if (currentAnswer != Answer::Menu)
        {
            return;
        }

        menu->popup(QCursor::pos());
        menu->activateWindow(); // so that a click elsewhere closes it (Windows)
    };

    QObject::connect(tray, &QSystemTrayIcon::activated, menu, std::move(onActivated));
}

} // namespace updraft::ui_style
