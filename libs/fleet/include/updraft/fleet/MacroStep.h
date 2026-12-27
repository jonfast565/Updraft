// +--------------------------------------------------------------------------------------------------+
// | File:        MacroStep.h                                                                         |
// | Description: One step of a macro.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/KeyCombo.h"
#include "updraft/fleet/MouseButton.h"

#include <string>

namespace updraft::fleet
{

// One step of a macro. Positions are 0..1 of the macro's display.
struct UPDRAFT_FLEET_EXPORT MacroStep
{
    enum class Kind
    {
        Move,
        Click,
        Wait,
        Key,
        Text,
        Press,
        Release,
        Scroll,
        Drag
    };
    Kind kind = Kind::Wait;
    // Move, and where a Drag starts
    double x = 0;
    double y = 0;
    // Drag
    double toX = 0;
    double toY = 0;
    int ms = 0;                             // Move, Drag: how long it takes; Wait
    MouseButton button = MouseButton::Left; // Click
    int count = 1;                          // Click: 1 to 3
    KeyCombo keys;                          // Key; Press and Release use its key alone
    std::string text;                       // Text (UTF-8; it is never logged)
    // Scroll, in lines; up and left are negative
    int dx = 0;
    int dy = 0;

    int durationMs() const;
};

} // namespace updraft::fleet
