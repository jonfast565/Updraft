// +--------------------------------------------------------------------------------------------------+
// | File:        OpDef.h                                                                             |
// | Description: An operator as compliance rules write it, and the comparison it stands for.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/RuleOp.h"

namespace updraft::fleet
{

struct OpDef
{
    const char* text;
    RuleOp op;
};

} // namespace updraft::fleet
