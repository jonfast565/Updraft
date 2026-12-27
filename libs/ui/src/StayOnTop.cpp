#include "updraft/ui/StayOnTop.h"

#include <QWindow>

namespace updraft::ui
{

void StayOnTop::everywhere(QWindow*) {}

void StayOnTop::front(QWindow* w)
{
    w->raise();
}

bool StayOnTop::isEverywhere(QWindow*)
{
    return true;
}

} // namespace updraft::ui
