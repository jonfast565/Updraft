// +--------------------------------------------------------------------------------------------------+
// | File:        RuleEngine.h                                                                        |
// | Description: Agents report facts, not verdicts, so rules can change without redeploying agents.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/Finding.h"
#include "updraft/rule_lang/Verdict.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// Agents report facts, not verdicts, so rules can change without redeploying agents. `facts` is a JSON object.
class UPDRAFT_RULE_LANG_EXPORT RuleEngine
{
public:
    static Finding evaluateCondition(const Condition& c, const base::Json& facts);
    static Finding evaluateExpr(const base::Json& node, const base::Json& facts);
    static Finding evaluate(const ComplianceRule& rule, const base::Json& facts,
                            const std::vector<std::string>& hostGroups);
    static std::vector<Finding> evaluateAll(const std::vector<ComplianceRule>& rules, const base::Json& facts,
                                            const std::vector<std::string>& hostGroups);
    // Share of applicable machines' findings that pass, 0..1; Unknown and Excepted count as not passing; -1 when none
    // apply.
    static double passRate(const std::vector<Finding>& findings);
    static std::string verdictLabel(Verdict v);

private:
    static std::string wantText(const Condition& r);
    static Finding combine(const std::vector<Finding>& parts, Verdict decisive);
};

} // namespace updraft::fleet
