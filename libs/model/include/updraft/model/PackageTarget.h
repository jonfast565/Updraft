// +--------------------------------------------------------------------------------------------------+
// | File:        PackageTarget.h                                                                     |
// | Description: The version of a system package that the policy names for a machine, or why none.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"

#include <string>

namespace updraft
{

struct UPDRAFT_MODEL_EXPORT PackageTarget
{
    std::string version; // "" = the policy names none for this machine
    std::string reason;
};

} // namespace updraft
