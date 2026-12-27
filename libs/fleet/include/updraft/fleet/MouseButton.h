// +--------------------------------------------------------------------------------------------------+
// | File:        MouseButton.h                                                                       |
// | Description: The mouse buttons that input sent to a remote screen can press.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <cstdint>

namespace updraft::fleet
{

enum class MouseButton : std::uint8_t
{
    Left,
    Right,
    Middle,
    Back,
    Forward
};

} // namespace updraft::fleet
