#include "updraft/ui/StayOnTop.h"

namespace updraft::ui {

void StayOnTop::everywhere(QWindow *) {}
bool StayOnTop::isEverywhere(QWindow *) { return true; }

} // namespace updraft::ui
