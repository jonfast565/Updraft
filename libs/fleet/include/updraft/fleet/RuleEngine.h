#pragma once
#include "updraft/fleet/ComplianceRule.h"
#include <QStringList>
#include <QVariantMap>
#include <QList>

namespace updraft::fleet {

// Unknown = the machine has not reported the fact (never "pass by default"); NotApplicable = the rule's host group
// does not include the machine.
enum class Verdict { Pass, Fail, Unknown, NotApplicable };

struct UPDRAFT_FLEET_EXPORT Finding {
    QString ruleId;
    Verdict verdict = Verdict::Unknown;
    QString evidence;   // "agent.version = 1.2.0 (needs >= 1.4.0)"
};

// Agents report facts, not verdicts, so rules can change without redeploying agents.
class UPDRAFT_FLEET_EXPORT RuleEngine {
public:
    static Finding evaluateCondition(const Condition &c, const QVariantMap &facts);
    static Finding evaluateExpr(const QJsonObject &node, const QVariantMap &facts);
    static Finding evaluate(const ComplianceRule &rule, const QVariantMap &facts, const QStringList &hostGroups);
    static QList<Finding> evaluateAll(const QList<ComplianceRule> &rules, const QVariantMap &facts, const QStringList &hostGroups);
    // Share of applicable machines' findings that pass, 0..1; Unknown counts as not passing; -1 when none apply.
    static double passRate(const QList<Finding> &findings);
    static QString verdictLabel(Verdict v);
};

} // namespace updraft::fleet
