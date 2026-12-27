// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyChangesField.h                                                                |
// | Description: A field a policy change may have: its name, its type and whether it is needed.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PolicyChangesType.h"

namespace updraft::publish
{

struct PolicyChangesField
{
    const char* name;
    PolicyChangesType type;
    bool needed;
};

} // namespace updraft::publish
