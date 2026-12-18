#include "updraft/fleet/RuleSchema.h"

#include <algorithm>

namespace updraft::fleet {

const QList<ObjectDef> &RuleSchema::objects()
{
    static const QList<ObjectDef> defs = {
        {"agent", "The update agent on the machine", false,
         {{"version", FieldType::Version, "agent.version", {}, "Agent release"},
          {"uptime", FieldType::Duration, "agent.uptime_s", "s", "Time since the agent started"},
          {"check_interval", FieldType::Duration, "agent.check_interval_min", "m", "How often it looks for updates"}}},
        {"reports", "The agent's outgoing reports", false,
         {{"queued", FieldType::Number, "reports.queued", {}, "Reports waiting to be sent"}}},
        {"os", "The operating system", false,
         {{"version", FieldType::Text, "os.version", {}, "Product name and version, e.g. macOS 27.2"},
          {"kernel", FieldType::Text, "os.kernel", {}, "Kernel version"}}},
        {"machine", "The machine itself", false,
         {{"platform", FieldType::Text, "platform", {}, "Platform id, e.g. macos-arm64"}}},
        {"disk", "Storage the agent uses", false,
         {{"free", FieldType::Size, "disk.free_gb", "GB", "Free space where the agent keeps its state"}}},
        {"product", "A product managed by the agent, written product.<name>.<field>", true,
         {{"installed", FieldType::Version, "product.%1.installed", {}, "Installed version"},
          {"channel", FieldType::Text, "product.%1.channel", {}, "Update channel"},
          {"ready", FieldType::Version, "product.%1.ready", {}, "Version downloaded and waiting to install"}}},
    };
    return defs;
}

const QList<Unit> &RuleSchema::sizeUnits()
{
    // factor = how many GB one of the unit is
    static const QList<Unit> u = {{"B", 1.0 / (1024.0 * 1024 * 1024)}, {"KB", 1.0 / (1024.0 * 1024)}, {"MB", 1.0 / 1024.0}, {"GB", 1.0}, {"TB", 1024.0}};
    return u;
}

const QList<Unit> &RuleSchema::durationUnits()
{
    // factor = how many seconds one of the unit is; converted to the field's base unit when used
    static const QList<Unit> u = {{"s", 1}, {"m", 60}, {"h", 3600}, {"d", 86400}};
    return u;
}

QStringList RuleSchema::keywords() { return {"rule", "for", "group", "and", "or", "not", "exists", "missing", "contains", "startswith", "true", "false"}; }

namespace {
struct OpDef { const char *text; RuleOp op; };
const OpDef kCompare[] = {{"==", RuleOp::Eq}, {"!=", RuleOp::Ne}, {"<", RuleOp::Lt}, {"<=", RuleOp::Le}, {">", RuleOp::Gt}, {">=", RuleOp::Ge}};
const OpDef kVersion[] = {{"==", RuleOp::Eq}, {"!=", RuleOp::Ne}, {"<", RuleOp::VersionLt}, {"<=", RuleOp::VersionLe}, {">", RuleOp::VersionGt}, {">=", RuleOp::VersionGe}};
const OpDef kText[] = {{"==", RuleOp::Eq}, {"!=", RuleOp::Ne}, {"contains", RuleOp::Contains}, {"startswith", RuleOp::StartsWith}};
const OpDef kBool[] = {{"==", RuleOp::Eq}, {"!=", RuleOp::Ne}};

template <size_t N> QList<OpDef> list(const OpDef (&a)[N]) { return QList<OpDef>(a, a + N); }

QList<OpDef> defsFor(FieldType t)
{
    switch (t) {
    case FieldType::Text: return list(kText);
    case FieldType::Bool: return list(kBool);
    case FieldType::Version: return list(kVersion);
    case FieldType::Number: case FieldType::Size: case FieldType::Duration: break;
    }
    return list(kCompare);
}

QString nearest(const QString &word, const QStringList &choices)
{
    const auto distance = [&](const QString &a) {   // edit distance, small strings only
        QList<int> prev(word.size() + 1), cur(word.size() + 1);
        for (int j = 0; j <= word.size(); ++j) prev[j] = j;
        for (int i = 1; i <= a.size(); ++i) {
            cur[0] = i;
            for (int j = 1; j <= word.size(); ++j) cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == word[j - 1] ? 0 : 1)});
            std::swap(prev, cur);
        }
        return prev[word.size()];
    };
    QString best;
    int bestD = 3;   // farther than 2 edits is not a typo
    for (const QString &c : choices)
        if (const int d = distance(c); d < bestD) { bestD = d; best = c; }
    return best;
}

QString suggest(const QString &word, const QStringList &choices)
{
    const QString n = nearest(word, choices);
    return n.isEmpty() ? QStringLiteral("; choices are %1").arg(choices.join(QStringLiteral(", "))) : QStringLiteral("; did you mean '%1'?").arg(n);
}
} // namespace

QStringList RuleSchema::operatorsFor(FieldType t)
{
    QStringList out;
    for (const OpDef &d : defsFor(t)) out << QString::fromLatin1(d.text);
    return out;
}

bool RuleSchema::allows(FieldType t, const QString &op) { return operatorsFor(t).contains(op); }

RuleOp RuleSchema::ruleOp(FieldType t, const QString &op)
{
    for (const OpDef &d : defsFor(t)) if (op == QLatin1String(d.text)) return d.op;
    return RuleOp::Eq;
}

QString RuleSchema::opText(FieldType t, RuleOp op)
{
    for (const OpDef &d : defsFor(t)) if (d.op == op) return QString::fromLatin1(d.text);
    return {};
}

QString RuleSchema::typeName(FieldType t)
{
    switch (t) {
    case FieldType::Text: return QStringLiteral("text");
    case FieldType::Number: return QStringLiteral("number");
    case FieldType::Bool: return QStringLiteral("bool");
    case FieldType::Version: return QStringLiteral("version");
    case FieldType::Size: return QStringLiteral("size");
    case FieldType::Duration: return QStringLiteral("duration");
    }
    return {};
}

std::optional<ResolvedField> RuleSchema::resolve(const QString &path, QString *why)
{
    const auto fail = [&](const QString &m) { if (why) *why = m; return std::optional<ResolvedField>(); };
    const QStringList parts = path.split(u'.');
    QStringList objectNames;
    for (const ObjectDef &o : objects()) objectNames << o.name;
    const ObjectDef *obj = nullptr;
    for (const ObjectDef &o : objects()) if (o.name == parts.first()) obj = &o;
    if (!obj) return fail(QStringLiteral("unknown object '%1'%2").arg(parts.first(), suggest(parts.first(), objectNames)));
    ResolvedField r;
    r.object = obj;
    int next = 1;
    if (obj->keyed) {
        if (parts.size() < 3 || parts[1].isEmpty()) return fail(QStringLiteral("'%1' needs a name: %1.<name>.<field>").arg(obj->name));
        r.objectKey = parts[1];
        next = 2;
    }
    QStringList fieldNames;
    for (const FieldDef &f : obj->fields) fieldNames << f.name;
    if (parts.size() != next + 1 || parts.last().isEmpty()) return fail(QStringLiteral("'%1' is not a field; %2 has %3").arg(path, obj->name, fieldNames.join(QStringLiteral(", "))));
    for (const FieldDef &f : obj->fields)
        if (f.name == parts.last()) { r.field = &f; r.factKey = obj->keyed ? f.factKey.arg(r.objectKey) : f.factKey; return r; }
    return fail(QStringLiteral("%1 has no field '%2'%3").arg(obj->name, parts.last(), suggest(parts.last(), fieldNames)));
}

QString RuleSchema::pathFor(const QString &factKey)
{
    for (const ObjectDef &o : objects())
        for (const FieldDef &f : o.fields) {
            if (!o.keyed) { if (f.factKey == factKey) return o.name + u'.' + f.name; continue; }
            const QStringList pieces = f.factKey.split(QStringLiteral("%1"));
            if (factKey.startsWith(pieces[0]) && factKey.endsWith(pieces[1]) && factKey.size() > pieces[0].size() + pieces[1].size())
                return o.name + u'.' + factKey.mid(pieces[0].size(), factKey.size() - pieces[0].size() - pieces[1].size()) + u'.' + f.name;
        }
    return {};
}

const Unit *RuleSchema::findUnit(FieldType t, const QString &name)
{
    const QList<Unit> &units = t == FieldType::Size ? sizeUnits() : durationUnits();
    if (t != FieldType::Size && t != FieldType::Duration) return nullptr;
    for (const Unit &u : units) if (u.name == name) return &u;
    return nullptr;
}

QString RuleSchema::markdown()
{
    QString md;
    md += QStringLiteral("| Object | Field | Type | Fact it reads | Allowed operators |\n|---|---|---|---|---|\n");
    for (const ObjectDef &o : objects())
        for (const FieldDef &f : o.fields) {
            const QString path = o.keyed ? QStringLiteral("%1.<name>.%2").arg(o.name, f.name) : QStringLiteral("%1.%2").arg(o.name, f.name);
            md += QStringLiteral("| `%1` | %2 | %3%4 | `%5` | `%6`, `exists`, `missing` |\n")
                      .arg(path, f.description, typeName(f.type), f.baseUnit.isEmpty() ? QString() : QStringLiteral(" (reported in %1)").arg(f.baseUnit),
                           QString(f.factKey).replace(QStringLiteral("%1"), QStringLiteral("<name>")), operatorsFor(f.type).join(QStringLiteral("`, `")));
        }
    md += QStringLiteral("\nSize units: %1. Duration units: %2.\n").arg([] { QStringList n; for (const Unit &u : sizeUnits()) n << u.name; return n.join(QStringLiteral(", ")); }(),
                                                                          [] { QStringList n; for (const Unit &u : durationUnits()) n << u.name; return n.join(QStringLiteral(", ")); }());
    return md;
}

} // namespace updraft::fleet
