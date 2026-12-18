#include "updraft/fleet/ComplianceRule.h"
#include "updraft/core/Version.h"

#include <QRegularExpression>

namespace updraft::fleet {

namespace {
struct OpName { RuleOp op; const char *name; };
const OpName kOps[] = {
    {RuleOp::Eq, "eq"}, {RuleOp::Ne, "ne"}, {RuleOp::Lt, "lt"}, {RuleOp::Le, "le"}, {RuleOp::Gt, "gt"}, {RuleOp::Ge, "ge"},
    {RuleOp::VersionGe, "version_ge"}, {RuleOp::VersionLt, "version_lt"}, {RuleOp::Present, "present"}, {RuleOp::Absent, "absent"},
};
bool fail(QString *why, const QString &msg) { if (why) *why = msg; return false; }
} // namespace

QString RuleParser::opName(RuleOp op)
{
    for (const OpName &o : kOps) if (o.op == op) return QString::fromLatin1(o.name);
    return {};
}

std::optional<RuleOp> RuleParser::opFromName(const QString &name)
{
    for (const OpName &o : kOps) if (name == QLatin1String(o.name)) return o.op;
    return std::nullopt;
}

namespace {
bool validValue(const QJsonValue &v)
{
    if (v.isBool() || v.isDouble()) return true;
    return v.isString() && v.toString().size() <= 200;
}
} // namespace

std::optional<ComplianceRule> RuleParser::fromJson(const QJsonObject &o, QString *why)
{
    static const QRegularExpression idRe(QStringLiteral("^[a-z0-9._-]{1,40}$"));
    static const QRegularExpression factRe(QStringLiteral("^[A-Za-z0-9._-]{1,80}$"));
    static const QRegularExpression groupRe(QStringLiteral("^[A-Za-z0-9._-]{1,40}$"));
    ComplianceRule r;
    r.id = o.value(u"id").toString();
    r.title = o.value(u"title").toString();
    r.fact = o.value(u"fact").toString();
    r.hostGroup = o.value(u"host_group").toString();
    const auto op = opFromName(o.value(u"op").toString());
    if (!idRe.match(r.id).hasMatch()) { fail(why, QStringLiteral("rule id must be 1-40 of a-z 0-9 . _ -")); return std::nullopt; }
    if (r.title.isEmpty() || r.title.size() > 120) { fail(why, QStringLiteral("rule title must be 1-120 characters")); return std::nullopt; }
    if (!factRe.match(r.fact).hasMatch()) { fail(why, QStringLiteral("invalid fact key")); return std::nullopt; }
    if (!r.hostGroup.isEmpty() && !groupRe.match(r.hostGroup).hasMatch()) { fail(why, QStringLiteral("invalid host group")); return std::nullopt; }
    if (!op) { fail(why, QStringLiteral("unknown operator")); return std::nullopt; }
    r.op = *op;
    const bool needsValue = r.op != RuleOp::Present && r.op != RuleOp::Absent;
    if (needsValue && !validValue(o.value(u"value"))) { fail(why, QStringLiteral("rule needs a string, number or bool value")); return std::nullopt; }
    if (needsValue) r.value = o.value(u"value").toVariant();
    const bool versionOp = r.op == RuleOp::VersionGe || r.op == RuleOp::VersionLt;
    if (versionOp && !Version::parse(r.value.toString())) { fail(why, QStringLiteral("version operators need a semantic version value")); return std::nullopt; }
    return r;
}

QJsonObject RuleParser::toJson(const ComplianceRule &r)
{
    QJsonObject o{{"id", r.id}, {"title", r.title}, {"fact", r.fact}, {"op", opName(r.op)}};
    if (r.op != RuleOp::Present && r.op != RuleOp::Absent) o["value"] = QJsonValue::fromVariant(r.value);
    if (!r.hostGroup.isEmpty()) o["host_group"] = r.hostGroup;
    return o;
}

} // namespace updraft::fleet
