#pragma once
#include "updraft/ui/Export.h"

class QWidget;

namespace updraft::ui {

// Makes a window show wherever the person is, as far as the system lets an app: on macOS on every Space and over
// full-screen apps. Elsewhere the window flags already do it (a Wayland compositor decides for itself).
class UPDRAFT_UI_EXPORT StayOnTop {
public:
    static void everywhere(QWidget *w);
    static bool isEverywhere(QWidget *w);   // tests: what the window is set to; true where there is nothing to set
};

} // namespace updraft::ui
