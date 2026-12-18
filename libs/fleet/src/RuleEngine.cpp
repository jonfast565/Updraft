#include "updraft/fleet/RuleEngine.h"
#include "updraft/core/Version.h"

#include <QMetaType>
#include <functional>
#include <map>

namespace updraft::fleet {

namespace {

// Compares two facts as numbers when both read as numbers, otherwise as text. Returns <0, 0 or >0.
int compareValues(const QVariant &a, const QVariant &b)
{
    bool okA = false, okB = false;
    const double da = a.toDouble(&okA), db = b.toDouble(&okB);
    if (okA && okB) return da < db ? -1 : (da > db ? 1 : 0);
    return QString::compare(a.toString(), b.toString());
}

using Check = std::function<bool(const QVariant &fact, const QVariant &want)>;

// Bool facts compare as "true"/"false" text so a rule value of true matches a fact of true.
QVariant normalized(const QVariant &v) { return v.typeId() == QMetaType::Bool ? QVariant(v.toBool() ? "true" : "false") : v; }

bool versionCheck(const QVariant &fact, const QVariant &want, bool wantAtLeast)
{
    const auto f = Version::parse(fact.toString());
    const auto w = Version::parse(want.toString());
    if (!f || !w) return false;
    return wantAtLeast ? *f >= *w : *f < *w;
}

const std::map<RuleOp, Check> &checks()
{
    static const std::map<RuleOp, Check> table = {
        {RuleOp::Eq, [](const QVariant &f, const QVariant &w) { return compareValues(normalized(f), normalized(w)) == 0; }},
        {RuleOp::Ne, [](const QVariant &f, const QVariant &w) { return compareValues(normalized(f), normalized(w)) != 0; }},
        {RuleOp::Lt, [](const QVariant &f, const QVariant &w) { return compareValues(f, w) < 0; }},
        {RuleOp::Le, [](const QVariant &f, const QVariant &w) { return compareValues(f, w) <= 0; }},
        {RuleOp::Gt, [](const QVariant &f, const QVariant &w) { return compareValues(f, w) > 0; }},
        {RuleOp::Ge, [](const QVariant &f, const QVariant &w) { return compareValues(f, w) >= 0; }},
        {RuleOp::VersionGe, [](const QVariant &f, const QVariant &w) { return versionCheck(f, w, true); }},
        {RuleOp::VersionLt, [](const QVariant &f, const QVariant &w) { return versionCheck(f, w, false); }},
    };
    return table;
}

QString wantText(const ComplianceRule &r)
{
    switch (r.op) {
    case RuleOp::Eq: return QStringLiteral("= %1").arg(r.value.toString());
    case RuleOp::Ne: return QStringLiteral("not %1").arg(r.value.toString());
    case RuleOp::Lt: return QStringLiteral("< %1").arg(r.value.toString());
    case RuleOp::Le: return QStringLiteral("<= %1").arg(r.value.toString());
    case RuleOp::Gt: return QStringLiteral("> %1").arg(r.value.toString());
    case RuleOp::Ge: return QStringLiteral(">= %1").arg(r.value.toString());
    case RuleOp::VersionGe: return QStringLiteral("version >= %1").arg(r.value.toString());
    case RuleOp::VersionLt: return QStringLiteral("version < %1").arg(r.value.toString());
    case RuleOp::Present: return QStringLiteral("reported");
    case RuleOp::Absent: return QStringLiteral("not reported");
    }
    return {};
}

bool passes(const ComplianceRule &r, bool has, const QVariant &fact)
{
    if (r.op == RuleOp::Present) return has;
    if (r.op == RuleOp::Absent) return !has;
    return checks().at(r.op)(fact, r.value);
}

} // namespace

Finding RuleEngine::evaluate(const ComplianceRule &rule, const QVariantMap &facts, const QStringList &hostGroups)
{
    Finding f;
    f.ruleId = rule.id;
    if (!rule.hostGroup.isEmpty() && !hostGroups.contains(rule.hostGroup)) {
        f.verdict = Verdict::NotApplicable;
        return f;
    }
    const bool has = facts.contains(rule.fact);
    const bool absenceRule = rule.op == RuleOp::Absent || rule.op == RuleOp::Present;
    if (!has && !absenceRule) {
        f.verdict = Verdict::Unknown;
        f.evidence = QStringLiteral("%1 not reported").arg(rule.fact);
        return f;
    }
    const QVariant fact = facts.value(rule.fact);
    f.verdict = passes(rule, has, fact) ? Verdict::Pass : Verdict::Fail;
    f.evidence = has ? QStringLiteral("%1 = %2 (needs %3)").arg(rule.fact, fact.toString(), wantText(rule))
                     : QStringLiteral("%1 not reported (needs %2)").arg(rule.fact, wantText(rule));
    return f;
}

QList<Finding> RuleEngine::evaluateAll(const QList<ComplianceRule> &rules, const QVariantMap &facts, const QStringList &hostGroups)
{
    QList<Finding> out;
    out.reserve(rules.size());
    for (const ComplianceRule &r : rules) out << evaluate(r, facts, hostGroups);
    return out;
}

double RuleEngine::passRate(const QList<Finding> &findings)
{
    int applicable = 0, pass = 0;
    for (const Finding &f : findings) {
        if (f.verdict == Verdict::NotApplicable) continue;
        ++applicable;
        if (f.verdict == Verdict::Pass) ++pass;
    }
    return applicable == 0 ? -1.0 : double(pass) / applicable;
}

QString RuleEngine::verdictLabel(Verdict v)
{
    switch (v) {
    case Verdict::Pass: return QStringLiteral("Compliant");
    case Verdict::Fail: return QStringLiteral("Non-compliant");
    case Verdict::Unknown: return QStringLiteral("Unknown");
    case Verdict::NotApplicable: return QStringLiteral("Not applicable");
    }
    return {};
}

} // namespace updraft::fleet
