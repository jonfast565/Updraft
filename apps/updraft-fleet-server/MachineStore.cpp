#include "MachineStore.h"

#include "updraft/fleet/Presence.h"

#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

using namespace updraft::fleet;

namespace {

const QRegularExpression &machineRe() { static const QRegularExpression re(QStringLiteral("^[0-9a-f]{8,64}$")); return re; }
const QRegularExpression &factRe() { static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]{1,80}$")); return re; }
const QRegularExpression &groupRe() { static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]{1,40}$")); return re; }

bool plainText(const QString &s, int max) { return s.size() <= max && !s.contains(u'\n') && !s.contains(u'\r'); }

// Facts are scalars only (a string up to 120 characters, a number or a bool), so one agent cannot bloat the store.
bool validFacts(const QJsonObject &facts, QJsonObject *clean)
{
    if (facts.size() > MachineStore::kMaxFacts) return false;
    for (auto it = facts.begin(); it != facts.end(); ++it) {
        if (!factRe().match(it.key()).hasMatch()) return false;
        const QJsonValue v = it.value();
        const bool ok = v.isBool() || v.isDouble() || (v.isString() && plainText(v.toString(), 120));
        if (!ok) return false;
        clean->insert(it.key(), v);
    }
    return true;
}

bool validGroups(const QJsonArray &groups, QStringList *out)
{
    if (groups.size() > 20) return false;
    for (const QJsonValue &g : groups) {
        if (!groupRe().match(g.toString()).hasMatch()) return false;
        *out << g.toString();
    }
    return true;
}

QString isoNow(const QDateTime &t) { return t.toUTC().toString(Qt::ISODate); }

} // namespace

struct MachineStore::Row {
    QString id, platform, agent, label, hostname, lastSeen;
    QStringList groups;
    int intervalMinutes = kDefaultIntervalMinutes;
    QVariantMap facts;                       // reported facts plus the ones derived from the snapshot
    QJsonArray products;                     // [{product, installed, channel, mode, ready?}]
};

bool MachineStore::createTables(QString *err) const
{
    QSqlQuery q(db());
    const bool ok =
        q.exec(QStringLiteral(R"(CREATE TABLE IF NOT EXISTS machine_telemetry (
            machine TEXT PRIMARY KEY, received TEXT NOT NULL, platform TEXT, agent TEXT, host_groups TEXT, label TEXT,
            hostname TEXT, interval_min INTEGER, facts TEXT NOT NULL))")) &&
        q.exec(QStringLiteral(R"(CREATE TABLE IF NOT EXISTS telemetry_history (
            id INTEGER PRIMARY KEY, machine TEXT NOT NULL, metric TEXT NOT NULL, ts TEXT NOT NULL, value REAL NOT NULL))")) &&
        q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_history ON telemetry_history(machine, metric, id)")) &&
        q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS rules (id TEXT PRIMARY KEY, position INTEGER NOT NULL, json TEXT NOT NULL)"));
    if (!ok && err) *err = q.lastError().text();
    return ok;
}

bool MachineStore::storeTelemetry(const QJsonObject &o, const QString &now) const
{
    const QString machine = o.value(u"machine").toString();
    QJsonObject facts;
    QStringList groups;
    if (!machineRe().match(machine).hasMatch() || !validFacts(o.value(u"facts").toObject(), &facts)) return false;
    if (!validGroups(o.value(u"host_groups").toArray(), &groups)) return false;
    const QString label = o.value(u"label").toString(), hostname = o.value(u"hostname").toString();
    if (!plainText(label, 60) || !plainText(hostname, 100)) return false;
    const int interval = o.value(u"check_interval_minutes").toInt(kDefaultIntervalMinutes);
    if (interval < 1 || interval > 60 * 24 * 7) return false;

    QSqlQuery q(db());
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO machine_telemetry(machine, received, platform, agent, host_groups, label, hostname, interval_min, facts) VALUES (?,?,?,?,?,?,?,?,?)"));
    for (const QVariant &v : QVariantList{machine, now, o.value(u"platform").toString().left(40), o.value(u"agent").toString().left(40), groups.join(u','),
                                          label, hostname, interval, QString::fromUtf8(QJsonDocument(facts).toJson(QJsonDocument::Compact))})
        q.addBindValue(v);
    if (!q.exec()) return false;
    for (auto it = facts.begin(); it != facts.end(); ++it) {
        if (!it.value().isDouble()) continue;
        QSqlQuery h(db());
        h.prepare(QStringLiteral("INSERT INTO telemetry_history(machine, metric, ts, value) VALUES (?,?,?,?)"));
        for (const QVariant &v : QVariantList{machine, it.key(), now, it.value().toDouble()}) h.addBindValue(v);
        h.exec();
        QSqlQuery trim(db());
        trim.prepare(QStringLiteral("DELETE FROM telemetry_history WHERE machine = ? AND metric = ? AND id NOT IN "
                                    "(SELECT id FROM telemetry_history WHERE machine = ? AND metric = ? ORDER BY id DESC LIMIT ?)"));
        for (const QVariant &v : QVariantList{machine, it.key(), machine, it.key(), kHistoryPerMetric}) trim.addBindValue(v);
        trim.exec();
    }
    return true;
}

QList<MachineStore::Row> MachineStore::loadRows() const
{
    QMap<QString, Row> rows;
    QSqlQuery t(db());
    t.exec(QStringLiteral("SELECT machine, received, platform, agent, host_groups, label, hostname, interval_min, facts FROM machine_telemetry"));
    while (t.next()) {
        Row &r = rows[t.value(0).toString()];
        r.id = t.value(0).toString();
        r.lastSeen = t.value(1).toString();
        r.platform = t.value(2).toString();
        r.agent = t.value(3).toString();
        if (!t.value(4).toString().isEmpty()) r.groups = t.value(4).toString().split(u',');
        r.label = t.value(5).toString();
        r.hostname = t.value(6).toString();
        r.intervalMinutes = t.value(7).toInt();
        r.facts = QJsonDocument::fromJson(t.value(8).toString().toUtf8()).object().toVariantMap();
    }
    QSqlQuery s(db());
    s.exec(QStringLiteral("SELECT machine, received, platform, agent, host_groups, product, installed, channel, install_mode, ready, delivery FROM machine_state ORDER BY product"));
    while (s.next()) {
        Row &r = rows[s.value(0).toString()];
        r.id = s.value(0).toString();
        if (s.value(1).toString() > r.lastSeen) r.lastSeen = s.value(1).toString();
        if (r.platform.isEmpty()) r.platform = s.value(2).toString();
        if (r.agent.isEmpty()) r.agent = s.value(3).toString();
        if (r.groups.isEmpty() && !s.value(4).toString().isEmpty()) r.groups = s.value(4).toString().split(u',');
        const QString p = s.value(5).toString();
        QJsonObject po{{"product", p}, {"installed", s.value(6).toString()}, {"channel", s.value(7).toString()}, {"install_mode", s.value(8).toString()}};
        if (!s.value(9).toString().isEmpty()) po["ready"] = s.value(9).toString();
        if (!s.value(10).toString().isEmpty()) po["delivery"] = s.value(10).toString();
        r.products.append(po);
        r.facts.insert(QStringLiteral("product.%1.installed").arg(p), s.value(6).toString());
        r.facts.insert(QStringLiteral("product.%1.channel").arg(p), s.value(7).toString());
        if (!s.value(9).toString().isEmpty()) r.facts.insert(QStringLiteral("product.%1.ready").arg(p), s.value(9).toString());
    }
    for (Row &r : rows) {
        if (!r.agent.isEmpty()) r.facts.insert(QStringLiteral("agent.version"), r.agent);
        if (!r.platform.isEmpty()) r.facts.insert(QStringLiteral("platform"), r.platform);
    }
    return rows.values();
}

QList<ComplianceRule> MachineStore::loadRules() const
{
    QList<ComplianceRule> out;
    QSqlQuery q(db());
    q.exec(QStringLiteral("SELECT json FROM rules ORDER BY position"));
    while (q.next())
        if (const auto r = RuleParser::fromJson(QJsonDocument::fromJson(q.value(0).toString().toUtf8()).object())) out << *r;
    return out;
}

QJsonObject MachineStore::toJson(const Row &r, const QDateTime &now, const QList<ComplianceRule> &rules, bool detail) const
{
    const Presence presence = PresenceClassifier::classify(QDateTime::fromString(r.lastSeen, Qt::ISODate), now, r.intervalMinutes);
    const QList<Finding> findings = RuleEngine::evaluateAll(rules, r.facts, r.groups);
    int pass = 0, fail = 0, unknown = 0;
    QJsonArray fa;
    for (const Finding &f : findings) {
        if (f.verdict == Verdict::Pass) ++pass;
        else if (f.verdict == Verdict::Fail) ++fail;
        else if (f.verdict == Verdict::Unknown) ++unknown;
        if (f.verdict != Verdict::NotApplicable) fa.append(QJsonObject{{"rule", f.ruleId}, {"verdict", RuleEngine::verdictLabel(f.verdict)}, {"evidence", f.evidence}});
    }
    const double rate = RuleEngine::passRate(findings);
    QJsonObject o{{"id", r.id}, {"platform", r.platform}, {"agent", r.agent}, {"last_seen", r.lastSeen}, {"interval_minutes", r.intervalMinutes},
                  {"presence", PresenceClassifier::label(presence)}, {"products", r.products},
                  {"host_groups", QJsonArray::fromStringList(r.groups)},
                  {"compliance", QJsonObject{{"pass", pass}, {"fail", fail}, {"unknown", unknown}, {"rate", rate}}}};
    if (!r.label.isEmpty()) o["label"] = r.label;
    if (!r.hostname.isEmpty()) o["hostname"] = r.hostname;
    if (!detail) return o;
    o["facts"] = QJsonObject::fromVariantMap(r.facts);
    o["findings"] = fa;
    return o;
}

QJsonObject MachineStore::machines(const QDateTime &now) const
{
    const auto rules = loadRules();
    QJsonArray out;
    for (const Row &r : loadRows()) out.append(toJson(r, now, rules, false));
    return {{"machines", out}};
}

QJsonObject MachineStore::machine(const QString &id, const QDateTime &now) const
{
    const auto rules = loadRules();
    for (const Row &r : loadRows())
        if (r.id == id) return toJson(r, now, rules, true);
    return {};
}

QJsonObject MachineStore::history(const QString &id, const QString &metric) const
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT ts, value FROM telemetry_history WHERE machine = ? AND metric = ? ORDER BY id"));
    q.addBindValue(id);
    q.addBindValue(metric);
    q.exec();
    QJsonArray points;
    while (q.next()) points.append(QJsonObject{{"ts", q.value(0).toString()}, {"value", q.value(1).toDouble()}});
    return {{"metric", metric}, {"points", points}};
}

QJsonObject MachineStore::rules() const
{
    QJsonArray out;
    for (const ComplianceRule &r : loadRules()) out.append(RuleParser::toJson(r));
    return {{"rules", out}};
}

bool MachineStore::setRules(const QJsonArray &rules, QString *why) const
{
    if (rules.size() > kMaxRules) { if (why) *why = QStringLiteral("at most %1 rules").arg(kMaxRules); return false; }
    QList<ComplianceRule> parsed;
    QSet<QString> seen;
    for (const QJsonValue &v : rules) {
        QString reason;
        const auto r = RuleParser::fromJson(v.toObject(), &reason);
        if (!r || seen.contains(r->id)) { if (why) *why = r ? QStringLiteral("duplicate rule id %1").arg(r->id) : reason; return false; }
        seen.insert(r->id);
        parsed << *r;
    }
    QSqlDatabase d = db();
    d.transaction();
    QSqlQuery del(d);
    del.exec(QStringLiteral("DELETE FROM rules"));
    int pos = 0;
    for (const ComplianceRule &r : parsed) {
        QSqlQuery q(d);
        q.prepare(QStringLiteral("INSERT INTO rules(id, position, json) VALUES (?,?,?)"));
        for (const QVariant &v : QVariantList{r.id, pos++, QString::fromUtf8(QJsonDocument(RuleParser::toJson(r)).toJson(QJsonDocument::Compact))}) q.addBindValue(v);
        q.exec();
    }
    return d.commit();
}

QJsonObject MachineStore::compliance(const QDateTime &now) const
{
    Q_UNUSED(now)
    const auto rules = loadRules();
    const auto rows = loadRows();
    QJsonArray out;
    for (const ComplianceRule &rule : rules) {
        int pass = 0, fail = 0, unknown = 0;
        QJsonArray failing;
        for (const Row &r : rows) {
            const Finding f = RuleEngine::evaluate(rule, r.facts, r.groups);
            if (f.verdict == Verdict::Pass) ++pass;
            else if (f.verdict == Verdict::Unknown) ++unknown;
            else if (f.verdict == Verdict::Fail) { ++fail; failing.append(QJsonObject{{"machine", r.id}, {"label", r.label}, {"evidence", f.evidence}}); }
        }
        out.append(QJsonObject{{"id", rule.id}, {"title", rule.title}, {"pass", pass}, {"fail", fail}, {"unknown", unknown}, {"failing", failing}});
    }
    return {{"rules", out}, {"machines", rows.size()}};
}
