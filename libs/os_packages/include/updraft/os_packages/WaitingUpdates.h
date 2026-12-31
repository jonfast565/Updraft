// +--------------------------------------------------------------------------------------------------+
// | File:        WaitingUpdates.h                                                                    |
// | Description: How many updates a package manager still has for this system, or why that isn't     |
// |              known.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/os_packages/Export.h"

#include <optional>
#include <string>

namespace updraft::os_packages
{

// How many updates a package manager still has for this system, or why that isn't known.
struct UPDRAFT_OS_PACKAGES_EXPORT WaitingUpdates
{
    std::optional<int> count;
    std::string why; // output | stale; "" when there is a count
};

} // namespace updraft::os_packages
