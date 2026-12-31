// +--------------------------------------------------------------------------------------------------+
// | File:        Condition.h                                                                         |
// | Description: One test of one fact: "fact <op> value".                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/RuleOp.h"

#include <string>

namespace updraft::fleet
{

// One test of one fact: "fact <op> value".
struct Condition
{
    std::string fact; // fact key, e.g. "agent.version", "product.acme.installed"
    RuleOp op = RuleOp::Eq;
    base::Json value; // string, number or bool; null for Present/Absent
};

} // namespace updraft::fleet
