#include "updraft/ui_style/DockIcon.h"

#include <QEvent>
#include <QGuiApplication>
#include <QTimer>
#include <QWindow>

#include <algorithm>

#ifdef Q_OS_MACOS
#include <ApplicationServices/ApplicationServices.h>
#endif

namespace updraft::ui_style
{

DockIcon::DockIcon(QObject* parent)
    : QObject(parent)
{
    qApp->installEventFilter(this);
}

bool DockIcon::windowOpen()
{
    const auto open = [](const QWindow* window)
    {
        return window->isVisible() && window->type() == Qt::Window;
    };

    return std::ranges::any_of(QGuiApplication::topLevelWindows(), open);
}

bool DockIcon::shown() const
{
    return m_shown;
}

// Decided once the event loop runs again: one window may close as the next one opens.
bool DockIcon::eventFilter(QObject* watched, QEvent* event)
{
    const bool changes = event->type() == QEvent::Show || event->type() == QEvent::Hide;
    if (changes && !m_deciding && watched->isWindowType())
    {
        m_deciding = true;
        QTimer::singleShot(0, this, &DockIcon::decide);
    }

    return QObject::eventFilter(watched, event);
}

void DockIcon::decide()
{
    m_deciding = false;

    const bool wanted = windowOpen();

    if (wanted == m_shown)
    {
        return;
    }

    m_shown = wanted;

#ifdef Q_OS_MACOS
    if (QGuiApplication::platformName() != QLatin1String("cocoa"))
    {
        return; // tests without a screen never touch the Dock
    }

    ProcessSerialNumber self = { 0, kCurrentProcess };

    TransformProcessType(&self,
                         wanted ? kProcessTransformToForegroundApplication : kProcessTransformToUIElementApplication);
#endif
}

} // namespace updraft::ui_style
