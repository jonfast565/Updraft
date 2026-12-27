// +--------------------------------------------------------------------------------------------------+
// | File:        Keys.h                                                                              |
// | Description: Keys as USB HID usages (keyboard page 0x07): where a key is, not what a layout      |
// |              prints on it.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/fleet/MouseButton.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Keys as USB HID usages (keyboard page 0x07): where a key is, not what a layout prints on it.
class UPDRAFT_FLEET_EXPORT Keys
{
public:
    static constexpr std::uint16_t kCtrl = 0xE0; // the left ones
    static constexpr std::uint16_t kShift = 0xE1;
    static constexpr std::uint16_t kAlt = 0xE2;
    static constexpr std::uint16_t kMeta = 0xE3;
    static constexpr std::uint16_t kRightCtrl = 0xE4;
    static constexpr std::uint16_t kRightShift = 0xE5;
    static constexpr std::uint16_t kRightAlt = 0xE6;
    static constexpr std::uint16_t kRightMeta = 0xE7;

    static std::optional<std::uint16_t>
    usage(std::string_view name);                 // "a", "enter", "f5", "ctrl"; aliases like "cmd" too
    static std::string name(std::uint16_t usage); // the first name; "" for a key macros cannot name

    static bool modifier(std::uint16_t usage) { return usage >= kCtrl && usage <= kRightMeta; }

    static std::vector<std::uint16_t> all(); // every usage with a name

    static std::optional<MouseButton> button(std::string_view name); // left, right, middle, back, forward
    static std::string buttonName(MouseButton b);
};

} // namespace updraft::fleet
