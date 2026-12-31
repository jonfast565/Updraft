// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceRuleOpName.h                                                              |
// | Description: The word under which a compliance rule's operator is written.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/RuleOp.h"

#include <cmath>

namespace updraft::fleet
{

struct ComplianceRuleOpName
{
    RuleOp op;
    const char* name;
};

} // namespace updraft::fleet
