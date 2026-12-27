// Haiku's Qt does not hand "stays on top" on to the system.
#include "SystemWindow.h"
#include "updraft/ui/StayOnTop.h"

#include <QWindow>
#include <Application.h>
#include <Window.h>

namespace updraft::ui
{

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
