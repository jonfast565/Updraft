// Haiku's Qt does not hand "stays on top" on to the system.
#include "updraft/ui/StayOnTop.h"

#include <QWindow>

#include <Application.h>
#include <Window.h>

namespace updraft::ui
{

namespace
{

// Qt says nothing about the system's window behind one of its own, but it gives it the same title.
class SystemWindow
{
public:
    explicit SystemWindow(const QWindow* w)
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

    ~SystemWindow()
    {
        if (m_window)
        {
            m_window->Unlock();
        }
    }

    SystemWindow(const SystemWindow&) = delete;
    SystemWindow& operator=(const SystemWindow&) = delete;

    BWindow* operator->() const { return m_window; }

    explicit operator bool() const { return m_window; }

private:
    BWindow* m_window = nullptr; // locked
};

} // namespace

void StayOnTop::everywhere(QWindow* w)
{
    const SystemWindow s(w);

    if (!s)
    {
        return;
    }

    s->SetFeel(B_FLOATING_ALL_WINDOW_FEEL);
    s->SetWorkspaces(B_ALL_WORKSPACES);
}

void StayOnTop::front(QWindow* w)
{
    everywhere(w);
}

bool StayOnTop::isEverywhere(QWindow* w)
{
    const SystemWindow s(w);
    return !s || (s->Feel() == B_FLOATING_ALL_WINDOW_FEEL && s->Workspaces() == uint32(B_ALL_WORKSPACES));
}

} // namespace updraft::ui
