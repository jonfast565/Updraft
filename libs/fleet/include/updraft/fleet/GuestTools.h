// +--------------------------------------------------------------------------------------------------+
// | File:        GuestTools.h                                                                        |
// | Description: The guest tools a Linux guest needs in each hypervisor: package names, the same in  |
// |              Debian and Fedora families.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// The guest tools a Linux guest needs in each hypervisor: package names, the same in Debian and Fedora families.
class UPDRAFT_FLEET_EXPORT GuestTools
{
public:
    static std::vector<std::string> packages(BootProfile::Hypervisor h);
    static std::vector<BootProfile::Hypervisor> hypervisors();
    static std::string hypervisorName(BootProfile::Hypervisor h);
    static std::optional<BootProfile::Hypervisor> hypervisorFromName(std::string_view name);
};

} // namespace updraft::fleet
