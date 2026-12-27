// +--------------------------------------------------------------------------------------------------+
// | File:        Display.h                                                                           |
// | Description: One screen of a shared computer, with its size in pixels.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/fleet/DesktopGrant.h"

#include <string>

namespace updraft::desk
{

using Scope = fleet::DesktopGrant::Scope;

struct Display
{
    std::string name;
    // pixels
    int width = 0;
    int height = 0;
    bool primary = false;
};

} // namespace updraft::desk
