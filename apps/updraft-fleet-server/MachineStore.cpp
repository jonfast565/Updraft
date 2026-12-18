#include "MachineStore.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtText.h"
#include <set>
#include "updraft/core/QtTime.h"

#include "updraft/db/QtDb.h"
#include "updraft/fleet/Presence.h"
#include "updraft/core/QtTime.h"
#include "updraft/base/Time.h"

#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>

using namespace updraft::fleet;
using updraft::QtDb;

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

} // namespace

struct MachineStore::Row {
    QString id, platform, agent, label, hostname, lastSeen;
    QStringList groups;
    int intervalMinutes = kDefaultIntervalMinutes;
    QVariantMap facts;                       // reported facts plus the ones derived from the snapshot
    QJsonArray products;                     // [{product, installed, channel, mode, ready?}]
};

updraft::base::Json MachineStore::factsOf(const Row &r) { return updraft::QtJson::fromQt(QJsonObject::fromVariantMap(r.facts)); }

bool MachineStore::createTables(QString *err) const
{
    const bool ok =
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS machine_telemetry (
            machine TEXT PRIMARY KEY, received TEXT NOT NULL, platform TEXT, agent TEXT, host_groups TEXT, label TEXT,
            hostname TEXT, interval_min INTEGER, facts TEXT NOT NULL))") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS telemetry_history (
            id $ID, machine TEXT NOT NULL, metric TEXT NOT NULL, ts TEXT NOT NULL, value $REAL NOT NULL))") &&
        m_db.execute("CREATE INDEX IF NOT EXISTS idx_history ON telemetry_history(machine, metric, id)") &&
        m_db.execute("CREATE TABLE IF NOT EXISTS rules (id TEXT PRIMARY KEY, position INTEGER NOT NULL, json TEXT NOT NULL)");
    if (!ok && err) *err = QString::fromStdString(m_db.lastError());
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

    if (!m_db.execute("INSERT INTO machine_telemetry(machine, received, platform, agent, host_groups, label, hostname, interval_min, facts) VALUES (?,?,?,?,?,?,?,?,?) "
                      "ON CONFLICT(machine) DO UPDATE SET received = excluded.received, platform = excluded.platform, agent = excluded.agent, host_groups = excluded.host_groups, "
                      "label = excluded.label, hostname = excluded.hostname, interval_min = excluded.interval_min, facts = excluded.facts",
                      {QtDb::text(machine), QtDb::text(now), QtDb::text(o.value(u"platform").toString().left(40)), QtDb::text(o.value(u"agent").toString().left(40)),
                       QtDb::text(groups.join(u',')), QtDb::text(label), QtDb::text(hostname), QtDb::num(interval),
                       QtDb::text(QString::fromUtf8(QJsonDocument(facts).toJson(QJsonDocument::Compact)))}))
        return false;
    for (auto it = facts.begin(); it != facts.end(); ++it) {
        if (!it.value().isDouble()) continue;
        m_db.execute("INSERT INTO telemetry_history(machine, metric, ts, value) VALUES (?,?,?,?)",
                     {QtDb::text(machine), QtDb::text(it.key()), QtDb::text(now), it.value().toDouble()});
        m_db.execute("DELETE FROM telemetry_history WHERE machine = ? AND metric = ? AND id NOT IN "
                     "(SELECT id FROM telemetry_history WHERE machine = ? AND metric = ? ORDER BY id DESC LIMIT ?)",
                     {QtDb::text(machine), QtDb::text(it.key()), QtDb::text(machine), QtDb::text(it.key()), QtDb::num(kHistoryPerMetric)});
    }
    return true;
}

QList<MachineStore::Row> MachineStore::loadRows() const
{
    QMap<QString, Row> rows;
    if (const auto t = m_db.query("SELECT machine, received, platform, agent, host_groups, label, hostname, interval_min, facts FROM machine_telemetry")) {
        for (const updraft::db::Row &q : *t) {
            Row &r = rows[QtDb::str(q, 0)];
            r.id = QtDb::str(q, 0);
            r.lastSeen = QtDb::str(q, 1);
            r.platform = QtDb::str(q, 2);
            r.agent = QtDb::str(q, 3);
            if (!QtDb::str(q, 4).isEmpty()) r.groups = QtDb::str(q, 4).split(u',');
            r.label = QtDb::str(q, 5);
            r.hostname = QtDb::str(q, 6);
            r.intervalMinutes = int(q.integer(7));
            r.facts = QJsonDocument::fromJson(QtDb::str(q, 8).toUtf8()).object().toVariantMap();
        }
    }
    if (const auto st = m_db.query("SELECT machine, received, platform, agent, host_groups, product, installed, channel, install_mode, ready, delivery FROM machine_state ORDER BY product")) {
        for (const updraft::db::Row &s : *st) {
            Row &r = rows[QtDb::str(s, 0)];
            r.id = QtDb::str(s, 0);
            if (QtDb::str(s, 1) > r.lastSeen) r.lastSeen = QtDb::str(s, 1);
            if (r.platform.isEmpty()) r.platform = QtDb::str(s, 2);
            if (r.agent.isEmpty()) r.agent = QtDb::str(s, 3);
            if (r.groups.isEmpty() && !QtDb::str(s, 4).isEmpty()) r.groups = QtDb::str(s, 4).split(u',');
            const QString p = QtDb::str(s, 5);
            QJsonObject po{{"product", p}, {"installed", QtDb::str(s, 6)}, {"channel", QtDb::str(s, 7)}, {"install_mode", QtDb::str(s, 8)}};
            if (!QtDb::str(s, 9).isEmpty()) po["ready"] = QtDb::str(s, 9);
            if (!QtDb::str(s, 10).isEmpty()) po["delivery"] = QtDb::str(s, 10);
            r.products.append(po);
            r.facts.insert(QStringLiteral("product.%1.installed").arg(p), QtDb::str(s, 6));
            r.facts.insert(QStringLiteral("product.%1.channel").arg(p), QtDb::str(s, 7));
            if (!QtDb::str(s, 9).isEmpty()) r.facts.insert(QStringLiteral("product.%1.ready").arg(p), QtDb::str(s, 9));
        }
    }
    for (Row &r : rows) {
        if (!r.agent.isEmpty()) r.facts.insert(QStringLiteral("agent.version"), r.agent);
        if (!r.platform.isEmpty()) r.facts.insert(QStringLiteral("platform"), r.platform);
    }
    return rows.values();
}

std::vector<ComplianceRule> MachineStore::loadRules() const
{
    std::vector<ComplianceRule> out;
    if (const auto rows = m_db.query("SELECT json FROM rules ORDER BY position"))
        for (const updraft::db::Row &q : *rows)
            if (const auto j = updraft::base::Json::parse(QtDb::str(q, 0).toStdString()))
                if (const auto r = RuleParser::fromJson(*j)) out.push_back(*r);
    return out;
}

QJsonObject MachineStore::toJson(const Row &r, const QDateTime &now, const std::vector<ComplianceRule> &rules, bool detail) const
{
    const Presence presence = PresenceClassifier::classify(updraft::base::Time::parseIso(r.lastSeen.toStdString()), updraft::QtTime::toStd(now), r.intervalMinutes);
    const std::vector<Finding> findings = RuleEngine::evaluateAll(rules, factsOf(r), updraft::QtText::toStd(r.groups));
    int pass = 0, fail = 0, unknown = 0;
    QJsonArray fa;
    for (const Finding &f : findings) {
        if (f.verdict == Verdict::Pass) ++pass;
        else if (f.verdict == Verdict::Fail) ++fail;
        else if (f.verdict == Verdict::Unknown) ++unknown;
        if (f.verdict != Verdict::NotApplicable) fa.append(QJsonObject{{"rule", QString::fromStdString(f.ruleId)}, {"verdict", QString::fromStdString(RuleEngine::verdictLabel(f.verdict))}, {"evidence", QString::fromStdString(f.evidence)}});
    }
    const double rate = RuleEngine::passRate(findings);
    QJsonObject o{{"id", r.id}, {"platform", r.platform}, {"agent", r.agent}, {"last_seen", r.lastSeen}, {"interval_minutes", r.intervalMinutes},
                  {"presence", QString::fromStdString(PresenceClassifier::label(presence))}, {"products", r.products},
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
    QJsonArray points;
    if (const auto rows = m_db.query("SELECT ts, value FROM telemetry_history WHERE machine = ? AND metric = ? ORDER BY id", {QtDb::text(id), QtDb::text(metric)}))
        for (const updraft::db::Row &q : *rows) points.append(QJsonObject{{"ts", QtDb::str(q, 0)}, {"value", q.real(1)}});
    return {{"metric", metric}, {"points", points}};
}

QJsonObject MachineStore::rules() const
{
    QJsonArray out;
    for (const ComplianceRule &r : loadRules()) out.append(updraft::QtJson::toQt(RuleParser::toJson(r)));
    return {{"rules", out}};
}

bool MachineStore::setRules(const QJsonArray &rules, QString *why) const
{
    if (rules.size() > kMaxRules) { if (why) *why = QStringLiteral("at most %1 rules").arg(kMaxRules); return false; }
    std::vector<ComplianceRule> parsed;
    std::set<std::string> seen;
    for (const QJsonValue &v : rules) {
        std::string reason;
        const auto r = RuleParser::fromJson(updraft::QtJson::fromQt(v), &reason);
        if (!r || seen.count(r->id)) { if (why) *why = r ? QStringLiteral("duplicate rule id %1").arg(QString::fromStdString(r->id)) : QString::fromStdString(reason); return false; }
        seen.insert(r->id);
        parsed.push_back(*r);
    }
    updraft::db::Transaction tx(m_db);
    if (!tx.started() || !m_db.execute("DELETE FROM rules")) return false;
    int pos = 0;
    for (const ComplianceRule &r : parsed)
        if (!m_db.execute("INSERT INTO rules(id, position, json) VALUES (?,?,?)",
                          {QtDb::text(QString::fromStdString(r.id)), QtDb::num(pos++), QtDb::text(QString::fromStdString(RuleParser::toJson(r).dump()))}))
            return false;
    return tx.commit();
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
            const Finding f = RuleEngine::evaluate(rule, factsOf(r), updraft::QtText::toStd(r.groups));
            if (f.verdict == Verdict::Pass) ++pass;
            else if (f.verdict == Verdict::Unknown) ++unknown;
            else if (f.verdict == Verdict::Fail) { ++fail; failing.append(QJsonObject{{"machine", r.id}, {"label", r.label}, {"evidence", QString::fromStdString(f.evidence)}}); }
        }
        out.append(QJsonObject{{"id", QString::fromStdString(rule.id)}, {"title", QString::fromStdString(rule.title)}, {"pass", pass}, {"fail", fail}, {"unknown", unknown}, {"failing", failing}});
    }
    return {{"rules", out}, {"machines", rows.size()}};
}
