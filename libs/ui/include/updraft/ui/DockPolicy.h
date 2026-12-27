// +--------------------------------------------------------------------------------------------------+
// | File:        DockPolicy.h                                                                        |
// | Description: The agent is a menu-bar app (no permanent Dock tile).                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

namespace updraft::ui
{

// The agent is a menu-bar app (no permanent Dock tile). On macOS it takes a Dock icon while its window is open and
// gives it back when the window closes. Nothing happens on other platforms or when the Qt platform is not the real
// Cocoa one (offscreen tests must never touch the Dock).
class UPDRAFT_UI_EXPORT DockPolicy
{
public:
    static void windowVisible(bool visible);
};

} // namespace updraft::ui
