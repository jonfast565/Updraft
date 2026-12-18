#include "FleetServer.h"

#include "updraft/db/QtDb.h"
#include "updraft/core/QtJson.h"
#include "updraft/core/QtTime.h"
#include "updraft/core/Version.h"

#include <QDateTime>
#include <QJsonArray>
#include <QRegularExpression>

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
        const FleetSummary::Filter f{r.query.queryItemValue(QStringLiteral("product"), QUrl::FullyDecoded).toStdString(),
                                     r.query.queryItemValue(QStringLiteral("channel"), QUrl::FullyDecoded).toStdString(), stale};
        QJsonObject out = updraft::QtJson::toQt(FleetSummary(*m_db).build(f, updraft::base::Time::now())).toObject();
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
