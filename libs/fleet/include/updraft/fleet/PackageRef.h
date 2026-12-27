// +--------------------------------------------------------------------------------------------------+
// | File:        PackageRef.h                                                                        |
// | Description: A system package by name, with a version or the newest there is.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT PackageRef
{
    std::string name;
    std::string version; // "" = the newest the machine's repositories have
};

} // namespace updraft::fleet
