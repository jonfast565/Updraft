#include "SystemWindow.h"

#include <QWindow>
#include <Application.h>
#include <Window.h>
#include <QByteArray>

namespace updraft::ui
{

SystemWindow::SystemWindow(const QWindow* w)
{
    const QByteArray title = w->title().toUtf8();
    for (int32 i = 0; be_app && i < be_app->CountWindows(); ++i)
    {
        BWindow* at = be_app->WindowAt(i);

        if (!at || at->LockWithTimeout(500000) != B_OK)
        {
            continue;
        }

        if (title == at->Title())
        {
            m_window = at;
            return;
        }

        at->Unlock();
    }
}

} // namespace updraft::ui
