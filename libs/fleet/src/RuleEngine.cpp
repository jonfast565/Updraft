#include "updraft/fleet/RuleEngine.h"
#include "updraft/core/Version.h"

#include <QJsonArray>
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

template <class Pred> bool versionCompare(const QVariant &fact, const QVariant &want, Pred pred)
{
    const auto f = Version::parse(fact.toString());
    const auto w = Version::parse(want.toString());
    return f && w && pred(Version::compare(*f, *w));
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
        {RuleOp::VersionGt, [](const QVariant &f, const QVariant &w) { return versionCompare(f, w, [](int c) { return c > 0; }); }},
        {RuleOp::VersionLe, [](const QVariant &f, const QVariant &w) { return versionCompare(f, w, [](int c) { return c <= 0; }); }},
        {RuleOp::Contains, [](const QVariant &f, const QVariant &w) { return f.toString().contains(w.toString(), Qt::CaseInsensitive); }},
        {RuleOp::StartsWith, [](const QVariant &f, const QVariant &w) { return f.toString().startsWith(w.toString(), Qt::CaseInsensitive); }},
    };
    return table;
}

QString wantText(const Condition &r)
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
    case RuleOp::VersionGt: return QStringLiteral("version > %1").arg(r.value.toString());
    case RuleOp::VersionLe: return QStringLiteral("version <= %1").arg(r.value.toString());
    case RuleOp::Contains: return QStringLiteral("containing %1").arg(r.value.toString());
    case RuleOp::StartsWith: return QStringLiteral("starting with %1").arg(r.value.toString());
    case RuleOp::Present: return QStringLiteral("reported");
    case RuleOp::Absent: return QStringLiteral("not reported");
    }
    return {};
}

bool passes(const Condition &r, bool has, const QVariant &fact)
{
    if (r.op == RuleOp::Present) return has;
    if (r.op == RuleOp::Absent) return !has;
    return checks().at(r.op)(fact, r.value);
}

} // namespace

// One condition against the machine's facts: Unknown when the fact is not reported (except for exists/missing tests).
Finding RuleEngine::evaluateCondition(const Condition &c, const QVariantMap &facts)
{
    Finding f;
    const bool has = facts.contains(c.fact);
    const bool absenceRule = c.op == RuleOp::Absent || c.op == RuleOp::Present;
    if (!has && !absenceRule) {
        f.verdict = Verdict::Unknown;
        f.evidence = QStringLiteral("%1 not reported").arg(c.fact);
        return f;
    }
    const QVariant fact = facts.value(c.fact);
    f.verdict = passes(c, has, fact) ? Verdict::Pass : Verdict::Fail;
    f.evidence = has ? QStringLiteral("%1 = %2 (needs %3)").arg(c.fact, fact.toString(), wantText(c))
                     : QStringLiteral("%1 not reported (needs %2)").arg(c.fact, wantText(c));
    return f;
}

namespace {
// Three-valued logic: a Fail decides "and", a Pass decides "or"; otherwise any Unknown leaves the answer Unknown.
// Evidence is the evidence of the parts that decided the answer.
Finding combine(const QList<Finding> &parts, Verdict decisive)
{
    Finding f;
    bool unknown = false;
    QStringList why;
    for (const Finding &p : parts) {
        if (p.verdict == decisive) why << p.evidence;
        unknown = unknown || p.verdict == Verdict::Unknown;
    }
    if (!why.isEmpty()) { f.verdict = decisive; f.evidence = why.join(QStringLiteral("; ")); return f; }
    if (unknown) { f.verdict = Verdict::Unknown; for (const Finding &p : parts) if (p.verdict == Verdict::Unknown) why << p.evidence; }
    else { f.verdict = decisive == Verdict::Fail ? Verdict::Pass : Verdict::Fail; for (const Finding &p : parts) why << p.evidence; }
    f.evidence = why.join(QStringLiteral("; "));
    return f;
}
} // namespace

Finding RuleEngine::evaluateExpr(const QJsonObject &node, const QVariantMap &facts)
{
    const auto kids = [&](QStringView key) { QList<Finding> out; for (const QJsonValue &k : node.value(key).toArray()) out << evaluateExpr(k.toObject(), facts); return out; };
    if (node.contains(u"all")) return combine(kids(u"all"), Verdict::Fail);
    if (node.contains(u"any")) return combine(kids(u"any"), Verdict::Pass);
    if (node.contains(u"not")) {
        Finding f = evaluateExpr(node.value(u"not").toObject(), facts);
        if (f.verdict == Verdict::Pass) f.verdict = Verdict::Fail;
        else if (f.verdict == Verdict::Fail) f.verdict = Verdict::Pass;
        return f;
    }
    const auto c = RuleParser::conditionFromJson(node);
    return c ? evaluateCondition(*c, facts) : Finding{};
}

Finding RuleEngine::evaluate(const ComplianceRule &rule, const QVariantMap &facts, const QStringList &hostGroups)
{
    if (!rule.hostGroup.isEmpty() && !hostGroups.contains(rule.hostGroup)) {
        Finding f;
        f.ruleId = rule.id;
        f.verdict = Verdict::NotApplicable;
        return f;
    }
    Finding f = rule.expr.isEmpty() ? evaluateCondition(rule, facts) : evaluateExpr(rule.expr, facts);
    f.ruleId = rule.id;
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
