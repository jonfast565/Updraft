// +--------------------------------------------------------------------------------------------------+
// | File:        TrayClicksMac.h                                                                     |
// | Description: Qt 6.11 (up to 6.11.2) asks the event of the moment how many clicks it was when a   |
// |              tray menu opens.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::ui_style
{

// Qt 6.11 (up to 6.11.2) asks the event of the moment how many clicks it was when a tray menu opens. On macOS 27 that
// can be an event of another kind, and asking it throws in the middle of opening: macOS then takes the menu for open,
// and the icon ignores left clicks from then on. Qt's report of the click is left out for such events; the menu opens
// without it. Can go once the oldest Qt we build with has "Don't assume the current event is a mouse event in the tray
// icon".
class TrayClicksMac
{
public:
    static void guard(); // once a tray icon is there; does nothing without Qt's cocoa platform
};

} // namespace updraft::ui_style
