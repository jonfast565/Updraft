#include "updraft/ui/Notice.h"

#include "updraft/ui/StayOnTop.h"

#include "updraft/quick_style/Engine.h"

namespace updraft::ui {

void Notice::make(const char *type, const char *property)
{
    m_window = quick_style::Engine::shared().window("Updraft.Agent", type, {{QString::fromLatin1(property), QVariant::fromValue(static_cast<QObject *>(this))}});
    m_window->setProperty("_q_showWithoutActivating", true);
}

void Notice::show()
{
    m_window->show();
    StayOnTop::front(m_window.get());
}

} // namespace updraft::ui
