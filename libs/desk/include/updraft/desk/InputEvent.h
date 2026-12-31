// +--------------------------------------------------------------------------------------------------+
// | File:        InputEvent.h                                                                        |
// | Description: One piece of mouse or keyboard input.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/fleet/MouseButton.h"

#include <cstdint>
#include <string>

namespace updraft::desk
{

using fleet::MouseButton;

// One piece of mouse or keyboard input. Positions are 0..1 of the display; keys are USB HID usages.
struct UPDRAFT_DESK_EXPORT InputEvent
{
    enum class Kind : std::uint8_t
    {
        Move = 1,
        Button,
        Scroll,
        Key,
        Text
    };
    static constexpr std::size_t kMaxText = 100; // bytes in one: each character takes its time (TypingPace)

    Kind kind = Kind::Move;
    int display = 0; // Move
    // Move
    double x = 0;
    double y = 0;
    MouseButton button = MouseButton::Left; // Button
    std::uint16_t usage = 0;                // Key
    bool down = false;                      // Button, Key
    // Scroll, in lines; up and left are negative
    double dx = 0;
    double dy = 0;
    std::string text; // Text: UTF-8, typed whatever the keyboard layout

    static InputEvent move(int display, double x, double y);
    static InputEvent press(MouseButton b, bool down);
    static InputEvent key(std::uint16_t usage, bool down);
    static InputEvent scroll(double dx, double dy);
    static InputEvent type(std::string utf8);
};

} // namespace updraft::desk
