#include "updraft/ui/Notice.h"

#include "updraft/ui/StayOnTop.h"

#include "updraft/quick_style/Engine.h"

#include <QGuiApplication>
#include <QScreen>

namespace updraft::ui
{

void Notice::make(const char* type, const char* property)
{
    m_window = quick_style::Engine::shared().window(
        "Updraft.Agent", type, { { QString::fromLatin1(property), QVariant::fromValue(static_cast<QObject*>(this)) } });
    m_window->setProperty("_q_showWithoutActivating", true);
}

void Notice::show()
{
    if (QGuiApplication::platformName() == u"haiku")
    {
        // it puts every window into the corner
        const QRect room = m_window->screen()->availableGeometry();

        m_window->setPosition(room.center() - QPoint(m_window->width() / 2, m_window->height() / 2));
    }

    m_window->show();
    StayOnTop::front(m_window.get());
}

} // namespace updraft::ui
