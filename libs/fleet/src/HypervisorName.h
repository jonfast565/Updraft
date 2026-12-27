// +--------------------------------------------------------------------------------------------------+
// | File:        HypervisorName.h                                                                    |
// | Description: The word under which a hypervisor is written in boot profiles, and its tools.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"

namespace updraft::fleet
{

struct HypervisorName
{
    BootProfile::Hypervisor h;
    const char* name;
    std::vector<std::string> tools;
};

} // namespace updraft::fleet
