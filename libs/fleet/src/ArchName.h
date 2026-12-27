// +--------------------------------------------------------------------------------------------------+
// | File:        ArchName.h                                                                          |
// | Description: The word under which a boot profile's architecture is written.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"

namespace updraft::fleet
{

struct ArchName
{
    BootProfile::Arch a;
    const char* name;
};

} // namespace updraft::fleet
