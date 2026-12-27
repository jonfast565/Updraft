// +--------------------------------------------------------------------------------------------------+
// | File:        NamedButton.h                                                                       |
// | Description: The name of a mouse button as macros write it.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/MouseButton.h"

namespace updraft::fleet
{

struct NamedButton
{
    const char* name;
    MouseButton button;
};

} // namespace updraft::fleet
