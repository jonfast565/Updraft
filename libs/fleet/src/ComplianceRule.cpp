#include "updraft/fleet/ComplianceRule.h"
#include "updraft/core/Version.h"

#include <QJsonArray>
#include <QRegularExpression>

namespace updraft::fleet {

namespace {
struct OpName { RuleOp op; const char *name; };
const OpName kOps[] = {
    {RuleOp::Eq, "eq"}, {RuleOp::Ne, "ne"}, {RuleOp::Lt, "lt"}, {RuleOp::Le, "le"}, {RuleOp::Gt, "gt"}, {RuleOp::Ge, "ge"},
    {RuleOp::VersionGe, "version_ge"}, {RuleOp::VersionLt, "version_lt"}, {RuleOp::Present, "present"}, {RuleOp::Absent, "absent"},
    {RuleOp::VersionGt, "version_gt"}, {RuleOp::VersionLe, "version_le"}, {RuleOp::Contains, "contains"}, {RuleOp::StartsWith, "startswith"},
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

std::optional<Condition> RuleParser::conditionFromJson(const QJsonObject &o, QString *why)
{
    static const QRegularExpression factRe(QStringLiteral("^[A-Za-z0-9._-]{1,80}$"));
    Condition c;
    c.fact = o.value(u"fact").toString();
    const auto op = opFromName(o.value(u"op").toString());
    if (!factRe.match(c.fact).hasMatch()) { fail(why, QStringLiteral("invalid fact key")); return std::nullopt; }
    if (!op) { fail(why, QStringLiteral("unknown operator")); return std::nullopt; }
    c.op = *op;
    const bool needsValue = c.op != RuleOp::Present && c.op != RuleOp::Absent;
    if (needsValue && !validValue(o.value(u"value"))) { fail(why, QStringLiteral("rule needs a string, number or bool value")); return std::nullopt; }
    if (needsValue) c.value = o.value(u"value").toVariant();
    const bool versionOp = c.op == RuleOp::VersionGe || c.op == RuleOp::VersionLt || c.op == RuleOp::VersionGt || c.op == RuleOp::VersionLe;
    if (versionOp && !Version::parse(c.value.toString())) { fail(why, QStringLiteral("version operators need a semantic version value")); return std::nullopt; }
    const bool textOp = c.op == RuleOp::Contains || c.op == RuleOp::StartsWith;
    if (textOp && (c.value.typeId() != QMetaType::QString || c.value.toString().isEmpty())) { fail(why, QStringLiteral("text operators need a non-empty text value")); return std::nullopt; }
    return c;
}

QJsonObject RuleParser::conditionToJson(const Condition &c)
{
    QJsonObject o{{"fact", c.fact}, {"op", opName(c.op)}};
    if (c.op != RuleOp::Present && c.op != RuleOp::Absent) o["value"] = QJsonValue::fromVariant(c.value);
    return o;
}

bool RuleParser::validExpr(const QJsonObject &node, int depth, int *leaves, QString *why)
{
    if (depth > ComplianceRule::kMaxDepth) return fail(why, QStringLiteral("rule is nested too deeply"));
    const bool all = node.contains(u"all"), any = node.contains(u"any"), no = node.contains(u"not");
    if (int(all) + int(any) + int(no) > 1 || ((all || any || no) && node.size() != 1)) return fail(why, QStringLiteral("a rule node is exactly one of all, any, not or a condition"));
    if (all || any) {
        const QJsonArray kids = node.value(all ? u"all" : u"any").toArray();
        if (kids.size() < 2) return fail(why, QStringLiteral("all/any need at least two parts"));
        for (const QJsonValue &k : kids) if (!k.isObject() || !validExpr(k.toObject(), depth + 1, leaves, why)) return false;
        return true;
    }
    if (no) return node.value(u"not").isObject() && validExpr(node.value(u"not").toObject(), depth + 1, leaves, why);
    if (++*leaves > ComplianceRule::kMaxLeaves) return fail(why, QStringLiteral("rule has too many conditions"));
    return conditionFromJson(node, why).has_value();
}

std::optional<ComplianceRule> RuleParser::fromJson(const QJsonObject &o, QString *why)
{
    static const QRegularExpression idRe(QStringLiteral("^[a-z0-9._-]{1,40}$"));
    static const QRegularExpression groupRe(QStringLiteral("^[A-Za-z0-9._-]{1,40}$"));
    ComplianceRule r;
    r.id = o.value(u"id").toString();
    r.title = o.value(u"title").toString();
    r.hostGroup = o.value(u"host_group").toString();
    if (!idRe.match(r.id).hasMatch()) { fail(why, QStringLiteral("rule id must be 1-40 of a-z 0-9 . _ -")); return std::nullopt; }
    if (r.title.isEmpty() || r.title.size() > 120) { fail(why, QStringLiteral("rule title must be 1-120 characters")); return std::nullopt; }
    if (!r.hostGroup.isEmpty() && !groupRe.match(r.hostGroup).hasMatch()) { fail(why, QStringLiteral("invalid host group")); return std::nullopt; }
    if (o.contains(u"expr")) {
        int leaves = 0;
        if (!o.value(u"expr").isObject() || !validExpr(o.value(u"expr").toObject(), 1, &leaves, why)) return std::nullopt;
        r.expr = o.value(u"expr").toObject();
        return r;
    }
    const auto c = conditionFromJson(o, why);
    if (!c) return std::nullopt;
    static_cast<Condition &>(r) = *c;
    return r;
}

QJsonObject RuleParser::toJson(const ComplianceRule &r)
{
    QJsonObject o = r.expr.isEmpty() ? conditionToJson(r) : QJsonObject{{"expr", r.expr}};
    o["id"] = r.id;
    o["title"] = r.title;
    if (!r.hostGroup.isEmpty()) o["host_group"] = r.hostGroup;
    return o;
}

} // namespace updraft::fleet
