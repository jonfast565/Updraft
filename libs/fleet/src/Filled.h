// +--------------------------------------------------------------------------------------------------+
// | File:        Filled.h                                                                            |
// | Description: A placeholder in boot files that is filled in for each machine, and the kind of     |
// |              profile it is for.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"

#include <optional>

namespace updraft::fleet
{

struct Filled
{
    const char* name;
    const char* about;
    std::optional<BootProfile::Kind> only;
};

} // namespace updraft::fleet
