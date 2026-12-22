#include "updraft/ui/StayOnTop.h"

namespace updraft::ui {

void StayOnTop::everywhere(QWidget *) {}
bool StayOnTop::isEverywhere(QWidget *) { return true; }

} // namespace updraft::ui
