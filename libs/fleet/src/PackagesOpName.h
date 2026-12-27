// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesOpName.h                                                                    |
// | Description: The word under which a package operation is written.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Packages.h"

namespace updraft::fleet
{

struct PackagesOpName
{
    Packages::Op op;
    const char* name;
};

} // namespace updraft::fleet
