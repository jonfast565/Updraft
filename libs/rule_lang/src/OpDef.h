// +--------------------------------------------------------------------------------------------------+
// | File:        OpDef.h                                                                             |
// | Description: An operator as compliance rules write it, and the comparison it stands for.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/RuleOp.h"

namespace updraft::fleet
{

struct OpDef
{
    const char* text;
    RuleOp op;
};

} // namespace updraft::fleet
