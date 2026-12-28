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
    const SystemWindow window(w);

    if (!window)
    {
        return;
    }

    window->SetFeel(B_FLOATING_ALL_WINDOW_FEEL);
    window->SetWorkspaces(B_ALL_WORKSPACES);
}

void StayOnTop::front(QWindow* w)
{
    everywhere(w);
}

bool StayOnTop::isEverywhere(QWindow* w)
{
    const SystemWindow window(w);

    return !window ||
           (window->Feel() == B_FLOATING_ALL_WINDOW_FEEL && window->Workspaces() == uint32(B_ALL_WORKSPACES));
}

} // namespace updraft::ui
