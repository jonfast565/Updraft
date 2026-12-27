// +--------------------------------------------------------------------------------------------------+
// | File:        VmSpec.h                                                                            |
// | Description: The architecture, processors, memory, disk and guest system of a virtual machine to |
// |              be made from nothing.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_FLEET_EXPORT VmSpec
{
    std::string arch = "arm64";   // arm64 | amd64
    int cpus = 2;                 // 1..16
    int memoryMib = 2048;         // 512..65536
    int diskGib = 20;             // 4..2048
    std::string guest = "debian"; // debian | ubuntu | rhel | other (the hypervisor's guest type)
};

} // namespace updraft::fleet
