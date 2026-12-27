#pragma once
#include "updraft/fleet/ComplianceRule.h"

#include <string>
#include <vector>

namespace updraft::fleet
{

// Unknown = the machine has not reported the fact, or reported that it could not find out (never "pass by default"); NotApplicable = the rule's host group
// does not include the machine.
// Excepted = it fails and somebody allowed that for a while (RuleException); the engine itself never says so.
enum class Verdict
{
    Pass,
    Fail,
    Unknown,
    NotApplicable,
    Excepted
};

struct UPDRAFT_FLEET_EXPORT Finding
{
    std::string ruleId;
    Verdict verdict = Verdict::Unknown;
    std::string evidence; // "agent.version = 1.2.0 (needs >= 1.4.0)"
};

// Agents report facts, not verdicts, so rules can change without redeploying agents. `facts` is a JSON object.
class UPDRAFT_FLEET_EXPORT RuleEngine
{
public:
    static Finding evaluateCondition(const Condition& c, const base::Json& facts);
    static Finding evaluateExpr(const base::Json& node, const base::Json& facts);
    static Finding evaluate(const ComplianceRule& rule, const base::Json& facts,
                            const std::vector<std::string>& hostGroups);
    static std::vector<Finding> evaluateAll(const std::vector<ComplianceRule>& rules, const base::Json& facts,
                                            const std::vector<std::string>& hostGroups);
    // Share of applicable machines' findings that pass, 0..1; Unknown and Excepted count as not passing; -1 when none apply.
    static double passRate(const std::vector<Finding>& findings);
    static std::string verdictLabel(Verdict v);
};

} // namespace updraft::fleet
