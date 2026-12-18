#include "FleetServer.h"

#include "updraft/db/QtDb.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/Version.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

using updraft::http::Request;
using updraft::QtDb;

FleetServer::FleetServer(Options o, QObject *parent) : QObject(parent), m_opt(std::move(o)) {}

FleetServer::~FleetServer()
{
    m_http.reset();
    m_reports.reset();
    m_machines.reset();
    m_commands.reset();   // the stores hold a reference to the database: they go first
    m_db.reset();
}

bool FleetServer::start(QString *err)
{
    QString url = m_opt.dbUrl;
    if (url.isEmpty()) url = m_opt.dataFile.isEmpty() ? QStringLiteral("sqlite::memory:") : QStringLiteral("sqlite://") + m_opt.dataFile;
    std::string why;
    m_db = updraft::db::Database::open(url.toStdString(), &why);
    if (!m_db) { *err = QString::fromStdString(why); return false; }
    m_machines = std::make_unique<MachineStore>(*m_db);
    m_commands = std::make_unique<CommandQueue>(*m_db);
    m_reports = std::make_unique<ReportStore>(*m_db, *m_machines, *m_commands);
    std::string tableErr;
    const bool ok = m_reports->createTables(&tableErr) && m_machines->createTables(&tableErr) && m_commands->createTables(&tableErr);
    if (!ok) { *err = QString::fromStdString(tableErr); return false; }
    m_http = std::make_unique<updraft::http::HttpServer>(m_opt.http, [this](const updraft::http::ResponderPtr &s, const Request &r) { handle(s, r); });
    return m_http->start(err);
}

void FleetServer::handle(const updraft::http::ResponderPtr &s, const Request &r)
{
    if (r.path == "/health") { s->sendJson(200, {{"ok", true}}); return; }
    if (r.path == "/v1/report") {
        if (r.method != "POST") { s->sendJson(405, {{"ok", false}, {"message", "use POST"}}); return; }
        if (!m_opt.reportToken.isEmpty() && !updraft::http::bearerMatches(r, m_opt.reportToken)) { s->sendJson(401, {{"ok", false}, {"message", "report token required"}}); return; }
        const auto o = updraft::http::parseObject(r.body);
        if (!o || !o->value(u"reports").isArray()) { s->sendJson(400, {{"ok", false}, {"message", "expected {\"reports\":[...]}"}}); return; }
        const QJsonArray reports = o->value(u"reports").toArray();
        if (reports.size() > 100) { s->sendJson(413, {{"ok", false}, {"message", "at most 100 reports per request"}}); return; }
        if (m_opt.keepBodies) receivedBodies << r.body;
        QJsonObject answer{{"ok", true}, {"accepted", m_reports->store(updraft::QtJson::fromQt(reports), updraft::base::Time::now())}};
        const QString machine = o->value(u"machine").toString();
        if (!machine.isEmpty()) {
            std::vector<std::string> groups;
            for (const QJsonValue &g : o->value(u"host_groups").toArray()) groups.push_back(g.toString().toStdString());
            answer["commands"] = updraft::QtJson::toQt(m_commands->deliverable(machine.toStdString(), groups, std::int64_t(o->value(u"after").toDouble(0)),
                                                                                updraft::base::Time::now()));
        }
        s->sendJson(200, answer);
        return;
    }
    if (r.path.startsWith("/admin/") && r.path != "/admin/fleet") { if (handleAdmin(s, r)) return; }
    if (r.path == "/admin/fleet") {
        if (!updraft::http::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, {{"ok", false}, {"message", "admin token required"}}); return; }
        if (r.method != "GET") { s->sendJson(405, {{"ok", false}, {"message", "use GET"}}); return; }
        bool ok = false;
        int stale = r.query.queryItemValue(QStringLiteral("stale_days")).toInt(&ok);
        if (!ok) stale = 7;
        QJsonObject out = summary(r.query.queryItemValue(QStringLiteral("product"), QUrl::FullyDecoded),
                                  r.query.queryItemValue(QStringLiteral("channel"), QUrl::FullyDecoded), stale);
        out["ok"] = true;
        s->sendJson(200, out);
        return;
    }
    s->sendJson(404, {{"ok", false}, {"message", "not found"}});
}

// The console API. Returns false for paths it does not own (the caller then answers 404).
bool FleetServer::handleAdmin(const updraft::http::ResponderPtr &s, const Request &r)
{
    static const QRegularExpression machinePath(QStringLiteral("^/admin/machines/([0-9a-f]{8,64})$"));
    if (r.path == "/admin/commands") return handleCommands(s, r);
    const bool known = r.path == "/admin/machines" || r.path == "/admin/rules" || r.path == "/admin/compliance" || machinePath.match(r.path).hasMatch();
    if (!known) return false;
    if (!updraft::http::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, {{"ok", false}, {"message", "admin token required"}}); return true; }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const bool put = r.method == "PUT";
    if (r.method != "GET" && !(put && r.path == "/admin/rules")) { s->sendJson(405, {{"ok", false}, {"message", "method not allowed"}}); return true; }
    QJsonObject out;
    const auto qt = [](const updraft::base::Json &j) { return updraft::QtJson::toQt(j).toObject(); };
    const auto stdNow = updraft::QtTime::toStd(now);
    if (r.path == "/admin/machines") out = qt(m_machines->machines(stdNow));
    else if (r.path == "/admin/compliance") out = qt(m_machines->compliance());
    else if (r.path == "/admin/rules" && !put) out = qt(m_machines->rules());
    else if (put) {
        const auto o = updraft::http::parseObject(r.body);
        std::string why;
        if (!o || !o->value(u"rules").isArray() || !m_machines->setRules(updraft::QtJson::fromQt(o->value(u"rules")), &why)) {
            s->sendJson(400, {{"ok", false}, {"message", why.empty() ? QStringLiteral("expected {\"rules\":[...]}") : QString::fromStdString(why)}});
            return true;
        }
        out = qt(m_machines->rules());
    } else {
        const QString id = machinePath.match(r.path).captured(1);
        const QString metric = r.query.queryItemValue(QStringLiteral("history"), QUrl::FullyDecoded);
        out = qt(metric.isEmpty() ? m_machines->machine(id.toStdString(), stdNow) : m_machines->history(id.toStdString(), metric.toStdString()));
        if (out.isEmpty()) { s->sendJson(404, {{"ok", false}, {"message", "unknown machine"}}); return true; }
    }
    out["ok"] = true;
    s->sendJson(200, out);
    return true;
}

bool FleetServer::handleCommands(const updraft::http::ResponderPtr &s, const Request &r)
{
    if (!updraft::http::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, {{"ok", false}, {"message", "admin token required"}}); return true; }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (r.method == "GET") {
        QJsonObject out = updraft::QtJson::toQt(m_commands->list(updraft::QtTime::toStd(now))).toObject();
        out["ok"] = true;
        s->sendJson(200, out);
        return true;
    }
    if (r.method != "POST") { s->sendJson(405, {{"ok", false}, {"message", "use GET or POST"}}); return true; }
    std::string id;
    const std::string why = m_commands->enqueue(r.body.toStdString(), updraft::QtTime::toStd(now), &id);
    if (!why.empty()) { s->sendJson(400, {{"ok", false}, {"message", QString::fromStdString(why)}}); return true; }
    s->sendJson(200, {{"ok", true}, {"id", QString::fromStdString(id)}});
    return true;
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
    const updraft::db::Params filter = productFilter.isEmpty() ? updraft::db::Params{} : updraft::db::Params{QtDb::text(productFilter)};
    const auto reportRows = m_db->query(productFilter.isEmpty()
                  ? "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports ORDER BY id"
                  : "SELECT product, machine, version, from_version, channel, outcome, error_code, rollback, kind, received FROM reports WHERE product = ? ORDER BY id", filter);
    for (const updraft::db::Row &q : reportRows.value_or(updraft::db::Rows{})) {
        Product &p = products[QtDb::str(q, 0)];
        Machine &m = p.machines[QtDb::str(q, 1)];
        const QString version = QtDb::str(q, 2), outcome = QtDb::str(q, 5), kind = QtDb::str(q, 8);
        if (m.version.isEmpty()) m.version = QtDb::str(q, 3);   // what it had before its first report
        if (outcome == u"succeeded") m.version = version;
        if (!QtDb::str(q, 4).isEmpty()) m.channel = QtDb::str(q, 4);
        m.lastSeen = QtDb::str(q, 9);
        p.outcomes[outcome]++;
        const bool failed = outcome == u"failed" || outcome == u"rolledback";
        if (failed) p.failures[{version, QtDb::str(q, 6)}]++;
        if (q.integer(7)) p.rollbacks++;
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
        const auto stateRows = m_db->query(productFilter.isEmpty() ? "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state"
                                                                   : "SELECT product, machine, installed, channel, ready, ready_reason, install_at, received FROM machine_state WHERE product = ?", filter);
        for (const updraft::db::Row &sq : stateRows.value_or(updraft::db::Rows{})) {
            Product &p = products[QtDb::str(sq, 0)];
            Machine &m = p.machines[QtDb::str(sq, 1)];
            if (!QtDb::str(sq, 2).isEmpty()) m.version = QtDb::str(sq, 2);
            if (!QtDb::str(sq, 3).isEmpty()) m.channel = QtDb::str(sq, 3);
            if (m.lastSeen.isEmpty() || QtDb::str(sq, 7) > m.lastSeen) m.lastSeen = QtDb::str(sq, 7);
            if (!QtDb::str(sq, 4).isEmpty())
                readyByProduct[QtDb::str(sq, 0)] << Ready{QtDb::str(sq, 4), QtDb::str(sq, 5), QtDb::str(sq, 6), QtDb::str(sq, 1)};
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
