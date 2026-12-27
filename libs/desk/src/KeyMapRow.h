// +--------------------------------------------------------------------------------------------------+
// | File:        KeyMapRow.h                                                                         |
// | Description: Usage (HID keyboard page), macOS virtual key, Windows set-1 scan code (0x100 = the  |
// |              E0 prefix), Linux evdev code, Haiku key code.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>

namespace updraft::desk
{

// Usage (HID keyboard page), macOS virtual key, Windows set-1 scan code (0x100 = the E0 prefix), Linux evdev code,
// Haiku key code. Windows reports Num Lock as 0x145 and Pause as 0x45.
struct KeyMapRow
{
    std::uint16_t usage;
    std::uint16_t mac;
    std::uint16_t scan;
    std::uint16_t evdev;
    std::uint16_t haiku;
};

} // namespace updraft::desk
