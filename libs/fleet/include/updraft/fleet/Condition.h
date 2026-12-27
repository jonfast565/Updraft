// +--------------------------------------------------------------------------------------------------+
// | File:        Condition.h                                                                         |
// | Description: One test of one fact: "fact <op> value".                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/RuleOp.h"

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
