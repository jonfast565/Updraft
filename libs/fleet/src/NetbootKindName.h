// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootKindName.h                                                                   |
// | Description: The word under which a kind of boot profile is written.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"

namespace updraft::fleet
{

struct NetbootKindName
{
    BootProfile::Kind k;
    const char* name;
};

} // namespace updraft::fleet
