// +--------------------------------------------------------------------------------------------------+
// | File:        Finding.h                                                                           |
// | Description: What checking one compliance rule on a machine found, with the evidence.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/Verdict.h"

#include <string>

namespace updraft::fleet
{

struct UPDRAFT_RULE_LANG_EXPORT Finding
{
    std::string ruleId;
    Verdict verdict = Verdict::Unknown;
    std::string evidence; // "agent.version = 1.2.0 (needs >= 1.4.0)"
};

} // namespace updraft::fleet
