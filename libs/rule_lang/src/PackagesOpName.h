// +--------------------------------------------------------------------------------------------------+
// | File:        PackagesOpName.h                                                                    |
// | Description: The word under which a package operation is written.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Packages.h"

namespace updraft::fleet
{

struct PackagesOpName
{
    Packages::Op op;
    const char* name;
};

} // namespace updraft::fleet
