#include "FleetServer.h"

#include "updraft/core/Version.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

using updraft::http::Request;

namespace {

bool validText(const QString &s, int max) { return s.size() <= max && !s.contains(u'\n') && !s.contains(u'\r'); }

const QStringList kOutcomes = {"succeeded", "failed", "rolledback", "awaiting-approval"};

} // namespace

FleetServer::FleetServer(Options o, QObject *parent) : QObject(parent), m_opt(std::move(o)), m_conn(QUuid::createUuid().toString(QUuid::WithoutBraces)) {}

FleetServer::~FleetServer()
{
    m_http.reset();
    { QSqlDatabase db = QSqlDatabase::database(m_conn, false); if (db.isOpen()) db.close(); }
    QSqlDatabase::removeDatabase(m_conn);
}

bool FleetServer::start(QString *err)
{
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_conn);
    db.setDatabaseName(m_opt.dataFile.isEmpty() ? QStringLiteral(":memory:") : m_opt.dataFile);
    if (!db.open()) { *err = db.lastError().text(); return false; }
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral(R"(CREATE TABLE IF NOT EXISTS reports (
            id INTEGER PRIMARY KEY, received TEXT NOT NULL, machine TEXT NOT NULL, platform TEXT, agent TEXT,
            product TEXT NOT NULL, from_version TEXT, version TEXT NOT NULL, channel TEXT, kind TEXT, automatic INTEGER,
            outcome TEXT NOT NULL, error_code TEXT, rollback INTEGER, ts TEXT))")) ||
        !q.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_reports_product ON reports(product, id)")) ||
        // the latest snapshot of each machine (what it has, what is downloaded and waiting, until when)
        !q.exec(QStringLiteral(R"(CREATE TABLE IF NOT EXISTS machine_state (
            machine TEXT NOT NULL, product TEXT NOT NULL, received TEXT NOT NULL, platform TEXT, agent TEXT, host_groups TEXT,
            installed TEXT, channel TEXT, install_mode TEXT, ready TEXT, ready_reason TEXT, install_at TEXT, delivery TEXT,
            PRIMARY KEY (machine, product)))"))) {
        *err = q.lastError().text();
        return false;
    }
    q.exec(QStringLiteral("ALTER TABLE machine_state ADD COLUMN delivery TEXT"));   // databases from before vendor installers; fails harmlessly when it exists
    m_machines = std::make_unique<MachineStore>(m_conn);
    m_commands = std::make_unique<CommandQueue>(m_conn);
    if (!m_machines->createTables(err) || !m_commands->createTables(err)) return false;
    m_http = std::make_unique<updraft::http::HttpServer>(m_opt.http, [this](QTcpSocket *s, const Request &r) { handle(s, r); });
    return m_http->start(err);
}

void FleetServer::handle(QTcpSocket *s, const Request &r)
{
    using updraft::http::sendJson;
    if (r.path == "/health") { sendJson(s, 200, {{"ok", true}}); return; }
    if (r.path == "/v1/report") {
        if (r.method != "POST") { sendJson(s, 405, {{"ok", false}, {"message", "use POST"}}); return; }
        if (!m_opt.reportToken.isEmpty() && !updraft::http::bearerMatches(r, m_opt.reportToken)) { sendJson(s, 401, {{"ok", false}, {"message", "report token required"}}); return; }
        const auto o = updraft::http::parseObject(r.body);
        if (!o || !o->value(u"reports").isArray()) { sendJson(s, 400, {{"ok", false}, {"message", "expected {\"reports\":[...]}"}}); return; }
        const QJsonArray reports = o->value(u"reports").toArray();
        if (reports.size() > 100) { sendJson(s, 413, {{"ok", false}, {"message", "at most 100 reports per request"}}); return; }
        if (m_opt.keepBodies) receivedBodies << r.body;
        QJsonObject answer{{"ok", true}, {"accepted", store(reports)}};
        const QString machine = o->value(u"machine").toString();
        if (!machine.isEmpty()) {
            QStringList groups;
            for (const QJsonValue &g : o->value(u"host_groups").toArray()) groups << g.toString();
            answer["commands"] = m_commands->deliverable(machine, groups, qint64(o->value(u"after").toDouble(0)), QDateTime::currentDateTimeUtc());
        }
        sendJson(s, 200, answer);
        return;
    }
    if (r.path.startsWith("/admin/") && r.path != "/admin/fleet") { if (handleAdmin(s, r)) return; }
    if (r.path == "/admin/fleet") {
        if (!updraft::http::bearerMatches(r, m_opt.adminToken)) { sendJson(s, 401, {{"ok", false}, {"message", "admin token required"}}); return; }
        if (r.method != "GET") { sendJson(s, 405, {{"ok", false}, {"message", "use GET"}}); return; }
        bool ok = false;
        int stale = r.query.queryItemValue(QStringLiteral("stale_days")).toInt(&ok);
        if (!ok) stale = 7;
        QJsonObject out = summary(r.query.queryItemValue(QStringLiteral("product"), QUrl::FullyDecoded),
                                  r.query.queryItemValue(QStringLiteral("channel"), QUrl::FullyDecoded), stale);
        out["ok"] = true;
        sendJson(s, 200, out);
        return;
    }
    sendJson(s, 404, {{"ok", false}, {"message", "not found"}});
}

// The console API. Returns false for paths it does not own (the caller then answers 404).
bool FleetServer::handleAdmin(QTcpSocket *s, const Request &r)
{
    using updraft::http::sendJson;
    static const QRegularExpression machinePath(QStringLiteral("^/admin/machines/([0-9a-f]{8,64})$"));
    if (r.path == "/admin/commands") return handleCommands(s, r);
    const bool known = r.path == "/admin/machines" || r.path == "/admin/rules" || r.path == "/admin/compliance" || machinePath.match(r.path).hasMatch();
    if (!known) return false;
    if (!updraft::http::bearerMatches(r, m_opt.adminToken)) { sendJson(s, 401, {{"ok", false}, {"message", "admin token required"}}); return true; }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const bool put = r.method == "PUT";
    if (r.method != "GET" && !(put && r.path == "/admin/rules")) { sendJson(s, 405, {{"ok", false}, {"message", "method not allowed"}}); return true; }
    QJsonObject out;
    if (r.path == "/admin/machines") out = m_machines->machines(now);
    else if (r.path == "/admin/compliance") out = m_machines->compliance(now);
    else if (r.path == "/admin/rules" && !put) out = m_machines->rules();
    else if (put) {
        const auto o = updraft::http::parseObject(r.body);
        QString why;
        if (!o || !o->value(u"rules").isArray() || !m_machines->setRules(o->value(u"rules").toArray(), &why)) {
            sendJson(s, 400, {{"ok", false}, {"message", why.isEmpty() ? QStringLiteral("expected {\"rules\":[...]}") : why}});
            return true;
        }
        out = m_machines->rules();
    } else {
        const QString id = machinePath.match(r.path).captured(1);
        const QString metric = r.query.queryItemValue(QStringLiteral("history"), QUrl::FullyDecoded);
        out = metric.isEmpty() ? m_machines->machine(id, now) : m_machines->history(id, metric);
        if (out.isEmpty()) { sendJson(s, 404, {{"ok", false}, {"message", "unknown machine"}}); return true; }
    }
    out["ok"] = true;
    sendJson(s, 200, out);
    return true;
}

bool FleetServer::handleCommands(QTcpSocket *s, const Request &r)
{
    using updraft::http::sendJson;
    if (!updraft::http::bearerMatches(r, m_opt.adminToken)) { sendJson(s, 401, {{"ok", false}, {"message", "admin token required"}}); return true; }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (r.method == "GET") {
        QJsonObject out = m_commands->list(now);
        out["ok"] = true;
        sendJson(s, 200, out);
        return true;
    }
    if (r.method != "POST") { sendJson(s, 405, {{"ok", false}, {"message", "use GET or POST"}}); return true; }
    QString id;
    const QString why = m_commands->enqueue(r.body, now, &id);
    if (!why.isEmpty()) { sendJson(s, 400, {{"ok", false}, {"message", why}}); return true; }
    sendJson(s, 200, {{"ok", true}, {"id", id}});
    return true;
}

// A state snapshot replaces everything known about that machine's products. Returns whether it was valid.
bool FleetServer::storeState(const QJsonObject &o, const QString &now)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{8,64}$"));
    static const QRegularExpression group(QStringLiteral("^[A-Za-z0-9._-]{1,40}$"));
    static const QStringList kReasons = {"approval", "window", "scheduled", "rollout", "next", "attended"};
    static const QStringList kModes = {"auto", "ask", "download-only"};
    const QString machine = o.value(u"machine").toString();
    const QJsonArray products = o.value(u"products").toArray();
    if (!hex.match(machine).hasMatch() || products.isEmpty() || products.size() > 50) return false;
    QStringList groups;
    for (const QJsonValue &g : o.value(u"host_groups").toArray()) {
        if (!group.match(g.toString()).hasMatch()) return false;
        groups << g.toString();
    }
    if (groups.size() > 20) return false;
    struct Row { QString product, installed, channel, mode, ready, reason, at, delivery; };
    QList<Row> rows;
    for (const QJsonValue &pv : products) {
        const QJsonObject p = pv.toObject();
        Row r{p.value(u"product").toString(), p.value(u"installed").toString(), p.value(u"channel").toString().left(40), p.value(u"install_mode").toString(),
              p.value(u"ready").toString(), p.value(u"ready_reason").toString(), p.value(u"install_at").toString(), p.value(u"delivery").toString()};
        if (r.product.isEmpty() || !validText(r.product, 100)) return false;
        if (!r.installed.isEmpty() && !updraft::Version::parse(r.installed)) return false;
        if (!r.mode.isEmpty() && !kModes.contains(r.mode)) return false;
        if (!r.delivery.isEmpty() && r.delivery != u"vendor") return false;
        if (!r.ready.isEmpty()) {
            if (!updraft::Version::parse(r.ready) || !kReasons.contains(r.reason)) return false;
            if (!r.at.isEmpty() && !QDateTime::fromString(r.at, Qt::ISODate).isValid()) return false;
        } else {
            r.reason.clear();
            r.at.clear();
        }
        rows << r;
    }
    QSqlDatabase db = QSqlDatabase::database(m_conn);
    QSqlQuery del(db);
    del.prepare(QStringLiteral("DELETE FROM machine_state WHERE machine = ?"));
    del.addBindValue(machine);
    del.exec();
    for (const Row &r : rows) {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO machine_state(machine, product, received, platform, agent, host_groups, installed, channel, install_mode, ready, ready_reason, install_at, delivery) "
                                 "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?)"));
        for (const QVariant &v : QVariantList{machine, r.product, now, o.value(u"platform").toString().left(40), o.value(u"agent").toString().left(40), groups.join(u','),
                                              r.installed, r.channel, r.mode, r.ready, r.reason, r.at, r.delivery})
            q.addBindValue(v);
        q.exec();
    }
    return true;
}

int FleetServer::store(const QJsonArray &reports)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{8,64}$"));
    QSqlDatabase db = QSqlDatabase::database(m_conn);
    db.transaction();
    int accepted = 0;
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    for (const QJsonValue &v : reports) {
        const QJsonObject o = v.toObject();
        if (o.value(u"type").toString() == u"state") { if (storeState(o, now)) ++accepted; continue; }
        if (o.value(u"type").toString() == u"command_result") { if (m_commands->storeResult(o, now)) ++accepted; continue; }
        if (o.value(u"type").toString() == u"telemetry") { if (m_machines->storeTelemetry(o, now)) ++accepted; continue; }
        const QString machine = o.value(u"machine").toString(), product = o.value(u"product").toString(),
                      version = o.value(u"version").toString(), outcome = o.value(u"outcome").toString();
        if (!hex.match(machine).hasMatch() || product.isEmpty() || !validText(product, 100) || !updraft::Version::parse(version) || !kOutcomes.contains(outcome)) continue;
        const QString from = o.value(u"from").toString();
        if (!from.isEmpty() && !updraft::Version::parse(from)) continue;
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT INTO reports(received, machine, platform, agent, product, from_version, version, channel, kind, automatic, outcome, error_code, rollback, ts) "
                                 "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
        q.addBindValue(now);
        q.addBindValue(machine);
        q.addBindValue(o.value(u"platform").toString().left(40));
        q.addBindValue(o.value(u"agent").toString().left(40));
        q.addBindValue(product);
        q.addBindValue(from);
        q.addBindValue(version);
        q.addBindValue(o.value(u"channel").toString().left(40));
        q.addBindValue(o.value(u"kind").toString().left(20));
        q.addBindValue(o.value(u"automatic").toBool() ? 1 : 0);
        q.addBindValue(outcome);
        q.addBindValue(o.value(u"error_code").toString().left(20));
        q.addBindValue(o.value(u"rollback").toBool() ? 1 : 0);
        q.addBindValue(o.value(u"ts").toString().left(40));
        if (q.exec()) ++accepted;
    }
    db.commit();
    return accepted;
}

// Per product: what each machine runs now (its last successful install), how the newest version is doing, which
// errors happen where, and which machines have gone quiet.
QJsonObject FleetServer::summary(const QString &productFilter, const QString &channelFilter, int staleDays) const
{
    struct Machine { QString version, channel, lastSeen; };
    struct Product {
        QMap<QString, Machine> machines;
        QMap<QString, int> outcomes;
        QMap<QPair<QString, QString>, int> failures;   // (version, error_code) -> count
        int rollbacks = 0;
        QHash<QString, QPair<int, int>> attempts;       // version -> (attempts, failed)
    };
    QMap<QString, Product> products;
    QSqlQuery q(QSqlDatabase::database(m_conn));
    q.prepare(productFilter.isEmpty()
                  ? QStringLiteral("SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports ORDER BY id")
                  : QStringLiteral("SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports WHERE product = ? ORDER BY id"));
    if (!productFilter.isEmpty()) q.addBindValue(productFilter);
    q.exec();
    while (q.next()) {
        Product &p = products[q.value(0).toString()];
        Machine &m = p.machines[q.value(1).toString()];
        const QString version = q.value(2).toString(), outcome = q.value(5).toString(), kind = q.value(8).toString();
        if (m.version.isEmpty()) m.version = q.value(3).toString();   // what it had before its first report
        if (outcome == u"succeeded") m.version = version;
        if (!q.value(4).toString().isEmpty()) m.channel = q.value(4).toString();
        m.lastSeen = q.value(9).toString();
        p.outcomes[outcome]++;
        const bool failed = outcome == u"failed" || outcome == u"rolledback";
        if (failed) p.failures[{version, q.value(6).toString()}]++;
        if (q.value(7).toInt()) p.rollbacks++;
        if (kind != u"rollback" && outcome != u"awaiting-approval") {
            auto &a = p.attempts[version];
            a.first++;
            if (failed) a.second++;
        }
    }
    // The snapshots: what a machine has right now is more current than the last install it reported
    struct Ready { QString version, reason, at; QString machine; };
    QMap<QString, QList<Ready>> readyByProduct;
    {
        QSqlQuery sq(QSqlDatabase::database(m_conn));
        sq.prepare(productFilter.isEmpty() ? QStringLiteral("SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state")
                                           : QStringLiteral("SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state WHERE product = ?"));
        if (!productFilter.isEmpty()) sq.addBindValue(productFilter);
        sq.exec();
        while (sq.next()) {
            Product &p = products[sq.value(0).toString()];
            Machine &m = p.machines[sq.value(1).toString()];
            if (!sq.value(2).toString().isEmpty()) m.version = sq.value(2).toString();
            if (!sq.value(3).toString().isEmpty()) m.channel = sq.value(3).toString();
            if (m.lastSeen.isEmpty() || sq.value(7).toString() > m.lastSeen) m.lastSeen = sq.value(7).toString();
            if (!sq.value(4).toString().isEmpty())
                readyByProduct[sq.value(0).toString()] << Ready{sq.value(4).toString(), sq.value(5).toString(), sq.value(6).toString(), sq.value(1).toString()};
        }
    }
    const QDateTime staleBefore = QDateTime::currentDateTimeUtc().addDays(-staleDays);
    QJsonArray out;
    for (auto it = products.cbegin(); it != products.cend(); ++it) {
        const Product &p = it.value();
        QMap<QString, int> versions;
        QJsonArray stale;
        int count = 0;
        for (auto m = p.machines.cbegin(); m != p.machines.cend(); ++m) {
            if (!channelFilter.isEmpty() && m->channel != channelFilter) continue;
            ++count;
            versions[m->version.isEmpty() ? QStringLiteral("(none)") : m->version]++;
            if (QDateTime::fromString(m->lastSeen, Qt::ISODate) < staleBefore)
                stale.append(QJsonObject{{"machine", m.key()}, {"version", m->version}, {"last_seen", m->lastSeen}});
        }
        if (count == 0) continue;
        QJsonArray va;
        for (auto v = versions.cbegin(); v != versions.cend(); ++v) va.append(QJsonObject{{"version", v.key()}, {"machines", v.value()}});
        QJsonArray fa;
        for (auto f = p.failures.cbegin(); f != p.failures.cend(); ++f)
            fa.append(QJsonObject{{"version", f.key().first}, {"error_code", f.key().second.isEmpty() ? QStringLiteral("unknown") : f.key().second}, {"count", f.value()}});
        QJsonObject outcomes;
        for (auto o = p.outcomes.cbegin(); o != p.outcomes.cend(); ++o) outcomes[o.key()] = o.value();
        QJsonObject product{{"product", it.key()}, {"machines", count}, {"versions", va}, {"outcomes", outcomes}, {"failures", fa},
                            {"rollbacks", p.rollbacks}, {"stale", stale}};
        // downloaded and waiting, by version and why; and when they will install
        QMap<QPair<QString, QString>, int> ready;
        QMap<QString, int> scheduled;
        for (const Ready &r : readyByProduct.value(it.key())) {
            if (!channelFilter.isEmpty() && p.machines.value(r.machine).channel != channelFilter) continue;
            ready[{r.version, r.reason}]++;
            if (!r.at.isEmpty() && (r.reason == u"scheduled" || r.reason == u"window")) scheduled[r.at]++;
        }
        if (!ready.isEmpty()) {
            QJsonArray ra;
            for (auto r = ready.cbegin(); r != ready.cend(); ++r) ra.append(QJsonObject{{"version", r.key().first}, {"reason", r.key().second}, {"machines", r.value()}});
            product["ready"] = ra;
        }
        if (!scheduled.isEmpty()) {
            QJsonArray sa;
            for (auto s = scheduled.cbegin(); s != scheduled.cend(); ++s) sa.append(QJsonObject{{"install_at", s.key()}, {"machines", s.value()}});
            product["scheduled"] = sa;
        }
        std::optional<updraft::Version> newest;
        for (auto a = p.attempts.cbegin(); a != p.attempts.cend(); ++a)
            if (const auto v = updraft::Version::parse(a.key()); v && (!newest || *newest < *v)) newest = v;
        if (newest) {
            const auto a = p.attempts.value(newest->toString());
            product["newest"] = QJsonObject{{"version", newest->toString()}, {"attempts", a.first}, {"failed", a.second},
                                            {"failure_rate", a.first ? double(a.second) / a.first : 0.0}};
        }
        out.append(product);
    }
    return {{"products", out}};
}
