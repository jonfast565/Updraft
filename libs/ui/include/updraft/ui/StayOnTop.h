// +--------------------------------------------------------------------------------------------------+
// | File:        StayOnTop.h                                                                         |
// | Description: Makes a window show wherever the person is, as far as the system lets an app: on    |
// |              macOS on every Space and over full-screen apps, on Haiku on every workspace.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

class QWindow;

namespace updraft::ui
{

// Makes a window show wherever the person is, as far as the system lets an app: on macOS on every Space and over
// full-screen apps, on Haiku on every workspace. Elsewhere the window flags already do it (a Wayland compositor decides
// for itself).
class UPDRAFT_UI_EXPORT StayOnTop
{
public:
    static void everywhere(QWindow* w);
    // Over the others, and nothing else: QWindow::raise() makes the whole app the active one on macOS, so that whoever
    // types into another app types into nothing.
    static void front(QWindow* w);
    static bool isEverywhere(QWindow* w); // tests: what the window is set to; true where there is nothing to set
};

} // namespace updraft::ui
