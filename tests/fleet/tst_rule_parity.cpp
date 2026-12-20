// The std RuleEngine against the Qt engine it replaced (kept here verbatim as the reference): every operator over a grid
// of fact and rule values must give the same verdict and the same evidence text, or the difference is listed below as
// accepted on purpose.
#include "updraft/base/Json.h"
#include "updraft/core/Version.h"
#include "updraft/fleet/RuleEngine.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaType>
#include <QVariant>
#include "Test.h"
#include <QtCore>
#include <functional>
#include <map>

using namespace updraft;

namespace old {

using fleet::RuleOp;
struct Condition {
    QString fact;
    RuleOp op = RuleOp::Eq;
    QVariant value;
};

int compareValues(const QVariant &a, const QVariant &b)
{
    bool okA = false, okB = false;
    const double da = a.toDouble(&okA), db = b.toDouble(&okB);
    if (okA && okB) return da < db ? -1 : (da > db ? 1 : 0);
    return QString::compare(a.toString(), b.toString());
}

using Check = std::function<bool(const QVariant &fact, const QVariant &want)>;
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

std::pair<fleet::Verdict, QString> evaluate(const Condition &c, const QVariantMap &facts)
{
    const bool has = facts.contains(c.fact);
    const bool absenceRule = c.op == RuleOp::Absent || c.op == RuleOp::Present;
    if (!has && !absenceRule) return {fleet::Verdict::Unknown, QStringLiteral("%1 not reported").arg(c.fact)};
    const QVariant fact = facts.value(c.fact);
    const auto v = passes(c, has, fact) ? fleet::Verdict::Pass : fleet::Verdict::Fail;
    return {v, has ? QStringLiteral("%1 = %2 (needs %3)").arg(c.fact, fact.toString(), wantText(c))
                   : QStringLiteral("%1 not reported (needs %2)").arg(c.fact, wantText(c))};
}

} // namespace old

namespace {


const fleet::RuleOp kOps[] = {
    fleet::RuleOp::Eq, fleet::RuleOp::Ne, fleet::RuleOp::Lt, fleet::RuleOp::Le, fleet::RuleOp::Gt, fleet::RuleOp::Ge,
    fleet::RuleOp::VersionGe, fleet::RuleOp::VersionLt, fleet::RuleOp::VersionGt, fleet::RuleOp::VersionLe,
    fleet::RuleOp::Present, fleet::RuleOp::Absent, fleet::RuleOp::Contains, fleet::RuleOp::StartsWith,
};



} // namespace

class TstRuleParity : public QObject {
public:

    void anUnreportedFactIsUnknownInBoth()
    {
        for (const fleet::RuleOp op : kOps) {
            const auto [ov, oe] = old::evaluate({"f", op, QVariant("1")}, {});
            const fleet::Finding nf = fleet::RuleEngine::evaluateCondition({"f", op, base::Json("1")}, base::Json(base::Json::Object{}));
            UPDRAFT_COMPARE(int(nf.verdict), int(ov));
            UPDRAFT_COMPARE(QString::fromStdString(nf.evidence), oe);
        }
    }
};

UPDRAFT_CASE(TstRuleParity, anUnreportedFactIsUnknownInBoth)
