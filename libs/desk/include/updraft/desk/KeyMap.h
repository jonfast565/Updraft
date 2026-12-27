// +--------------------------------------------------------------------------------------------------+
// | File:        KeyMap.h                                                                            |
// | Description: The same key in each platform's own numbers.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

#include <cstdint>
#include <optional>

namespace updraft::desk
{

// The same key in each platform's own numbers. Backends turn a USB HID usage into theirs; the viewer goes the other
// way.
class UPDRAFT_DESK_EXPORT KeyMap
{
public:
    static std::optional<std::uint16_t> macKey(std::uint16_t usage);      // a CGKeyCode
    static std::optional<std::uint16_t> windowsScan(std::uint16_t usage); // set 1, 0x100 added for an E0 key
    static std::optional<std::uint16_t> evdev(std::uint16_t usage);       // linux/input-event-codes.h; X11's is 8 more
    static std::optional<std::uint16_t> haikuKey(std::uint16_t usage);    // as in Haiku's key_map

    static std::optional<std::uint16_t> fromMac(std::uint32_t code);
    static std::optional<std::uint16_t> fromWindowsScan(std::uint32_t code);
    static std::optional<std::uint16_t> fromEvdev(std::uint32_t code);
};

} // namespace updraft::desk
