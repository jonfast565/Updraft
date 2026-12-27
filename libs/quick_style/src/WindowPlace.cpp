#include "updraft/quick_style/WindowPlace.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QWindow>

#include <algorithm>

namespace updraft::quick_style
{

namespace
{

constexpr int kApart = 24;

}

// A maximized window says nothing about its size otherwise, so what was kept of that stays.
void WindowPlace::save(QSettings& to, const QString& key, const QWindow& window)
{
    const Qt::WindowStates states = window.windowStates();
    to.setValue(key + QStringLiteral("-maximized"), states.testFlag(Qt::WindowMaximized));

    if (!(states & (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized)))
    {
        to.setValue(key, window.geometry());
    }
}

void WindowPlace::restore(const QSettings& from, const QString& key, QWindow& window)
{
    QRect was = from.value(key).toRect();
    const auto taken = [&]
    {
        const auto all = QGuiApplication::topLevelWindows();
        return std::any_of(all.begin(), all.end(),
                           [&](const QWindow* w)
                           {
                               return w != &window && w->isVisible() && w->geometry().topLeft() == was.topLeft();
                           });
    };

    while (was.isValid() && taken())
    {
        was.translate(kApart, kApart); // not right on top of another
    }

    if (was.isValid() && QGuiApplication::screenAt(was.center()))
    {
        window.setGeometry(was); // a screen that is gone takes no window along
    }

    if (from.value(key + QStringLiteral("-maximized")).toBool())
    {
        window.setWindowStates(Qt::WindowMaximized);
    }
}

void WindowPlace::keep(QSettings* settings, const QString& key, QWindow& window)
{
    if (!settings)
    {
        return;
    }

    restore(*settings, key, window);
    QObject::connect(&window, &QWindow::visibleChanged, &window,
                     [settings, key, w = &window](bool shown)
                     {
                         if (!shown)
                         {
                             save(*settings, key, *w);
                         }
                     });
}

// Not show(): that makes a maximized window small again.
void WindowPlace::bring(QWindow& window)
{
    window.setWindowStates(window.windowStates() & ~Qt::WindowStates(Qt::WindowMinimized));
    window.setVisible(true);
    window.raise();
    window.requestActivate();
}

} // namespace updraft::quick_style
