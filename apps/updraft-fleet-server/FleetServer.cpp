#include "FleetServer.h"

#include "FleetFields.h"
#include "updraft/base/Text.h"

#include <cstdlib>

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

FleetServer::FleetServer(Options o) : m_opt(std::move(o)) {}

FleetServer::~FleetServer()
{
    m_http.reset();
    m_reports.reset();
    m_machines.reset();
    m_commands.reset();   // the stores hold a reference to the database: they go first
    m_db.reset();
}

std::vector<std::string> FleetServer::receivedBodies() const
{
    std::lock_guard lock(m_bodiesLock);
    return m_bodies;
}

void FleetServer::clearReceivedBodies()
{
    std::lock_guard lock(m_bodiesLock);
    m_bodies.clear();
}

bool FleetServer::start(std::string *err)
{
    std::string url = m_opt.dbUrl;
    if (url.empty()) url = m_opt.dataFile.empty() ? "sqlite::memory:" : "sqlite://" + m_opt.dataFile;
    m_db = updraft::db::Database::open(url, err);
    if (!m_db) return false;
    m_machines = std::make_unique<MachineStore>(*m_db);
    m_commands = std::make_unique<CommandQueue>(*m_db);
    m_reports = std::make_unique<ReportStore>(*m_db, *m_machines, *m_commands);
    if (!m_reports->createTables(err) || !m_machines->createTables(err) || !m_commands->createTables(err)) return false;
    m_http = std::make_unique<HttpServer>(m_opt.http, [this](const ResponderPtr &s, const Request &r) { handle(s, r); });
    return m_http->start(err);
}

Json FleetServer::message(bool ok, const std::string &text)
{
    Json o;
    o.set("message", text).set("ok", ok);
    return o;
}

void FleetServer::handle(const ResponderPtr &s, const Request &r)
{
    if (r.path == "/health") {
        Json o;
        s->sendJson(200, o.set("ok", true));
        return;
    }
    if (r.path == "/v1/report") return handleReport(s, r);
    if (r.path.rfind("/admin/", 0) == 0 && r.path != "/admin/fleet" && handleAdmin(s, r)) return;
    if (r.path == "/admin/fleet") return handleFleet(s, r);
    s->sendJson(404, message(false, "not found"));
}

void FleetServer::handleReport(const ResponderPtr &s, const Request &r)
{
    if (r.method != "POST") return s->sendJson(405, message(false, "use POST"));
    if (!m_opt.reportToken.empty() && !HttpServer::bearerMatches(r, m_opt.reportToken)) return s->sendJson(401, message(false, "report token required"));
    const auto o = HttpServer::parseObject(r.body);
    if (!o || !(*o)["reports"].isArray()) return s->sendJson(400, message(false, "expected {\"reports\":[...]}"));
    const Json &reports = (*o)["reports"];
    if (reports.size() > 100) return s->sendJson(413, message(false, "at most 100 reports per request"));
    if (m_opt.keepBodies) {
        std::lock_guard lock(m_bodiesLock);
        m_bodies.push_back(r.body);
    }
    Json answer;
    answer.set("accepted", m_reports->store(reports, Time::now()));
    const std::string &machine = (*o)["machine"].asString();
    if (!machine.empty()) {
        std::vector<std::string> groups;
        for (const Json &g : (*o)["host_groups"].array()) groups.push_back(g.asString());
        answer.set("commands", m_commands->deliverable(machine, groups, std::int64_t((*o)["after"].asNumber(0)), Time::now()));
    }
    s->sendJson(200, answer.set("ok", true));
}

// stale_days as QString::toInt read it (surrounding spaces allowed, a sign allowed); 7 when it is not a number.
int FleetServer::staleDays(const std::string &text)
{
    const char *begin = text.c_str();
    char *end = nullptr;
    const long v = std::strtol(begin, &end, 10);
    while (end && *end == ' ') ++end;
    const bool ok = end != begin && end && *end == '\0' && v >= INT32_MIN && v <= INT32_MAX;
    return ok ? int(v) : 7;
}

void FleetServer::handleFleet(const ResponderPtr &s, const Request &r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) return s->sendJson(401, message(false, "admin token required"));
    if (r.method != "GET") return s->sendJson(405, message(false, "use GET"));
    const FleetSummary::Filter f{r.query.value("product"), r.query.value("channel"), staleDays(r.query.value("stale_days"))};
    Json out = FleetSummary(*m_db).build(f, Time::now());
    s->sendJson(200, out.set("ok", true));
}

// The console API. Returns false for paths it does not own (the caller then answers 404).
bool FleetServer::handleAdmin(const ResponderPtr &s, const Request &r)
{
    static const std::string machinePrefix = "/admin/machines/";
    if (r.path == "/admin/commands") return handleCommands(s, r);
    if (r.path == "/admin/jobs") return handleJobs(s, r);
    if (r.path.rfind("/admin/commands/", 0) == 0) return handleCommandDetail(s, r);
    if (r.path.rfind(machinePrefix, 0) == 0 && r.path.find("/installs") != std::string::npos) return handleInstallLogs(s, r);
    const bool machinePath = r.path.rfind(machinePrefix, 0) == 0 && FleetFields::machineId(r.path.substr(machinePrefix.size()));
    const bool known = r.path == "/admin/machines" || r.path == "/admin/rules" || r.path == "/admin/compliance" || machinePath;
    if (!known) return false;
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    const bool put = r.method == "PUT";
    if (r.method != "GET" && !(put && r.path == "/admin/rules")) { s->sendJson(405, message(false, "method not allowed")); return true; }
    if (put) {
        const auto o = HttpServer::parseObject(r.body);
        std::string why;
        if (!o || !(*o)["rules"].isArray() || !m_machines->setRules((*o)["rules"], &why)) {
            s->sendJson(400, message(false, why.empty() ? "expected {\"rules\":[...]}" : why));
            return true;
        }
    }
    bool found = true;
    Json out = adminView(r, &found);
    if (!found) { s->sendJson(404, message(false, "unknown machine")); return true; }
    s->sendJson(200, out.set("ok", true));
    return true;
}

Json FleetServer::adminView(const Request &r, bool *found) const
{
    const auto now = Time::now();
    if (r.path == "/admin/machines") return m_machines->machines(now);
    if (r.path == "/admin/compliance") return m_machines->compliance();
    if (r.path == "/admin/rules") return m_machines->rules();
    const std::string id = r.path.substr(std::string("/admin/machines/").size()), metric = r.query.value("history");
    Json out = metric.empty() ? m_machines->machine(id, now) : m_machines->history(id, metric);
    *found = !out.isNull();
    return out;
}

// /admin/jobs[?machine=]
bool FleetServer::handleJobs(const ResponderPtr &s, const Request &r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    if (r.method != "GET") { s->sendJson(405, message(false, "use GET")); return true; }
    const std::string machine = r.query.value("machine");
    if (!machine.empty() && !FleetFields::machineId(machine)) { s->sendJson(400, message(false, "machine must be a machine id")); return true; }
    Json out = m_commands->jobs(machine);
    s->sendJson(200, out.set("ok", true));
    return true;
}

// /admin/commands/<id>/machines, /admin/commands/<id>/script and /admin/commands/<id>/output?machine=&after=
bool FleetServer::handleCommandDetail(const ResponderPtr &s, const Request &r)
{
    const std::vector<std::string> parts = updraft::base::Text::split(r.path.substr(std::string("/admin/commands/").size()), '/');
    if (parts.size() != 2 || (parts[1] != "machines" && parts[1] != "output" && parts[1] != "script")) return false;
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    if (r.method != "GET") { s->sendJson(405, message(false, "use GET")); return true; }
    const std::string machine = r.query.value("machine");
    if (parts[1] == "output" && !FleetFields::machineId(machine)) { s->sendJson(400, message(false, "machine must be a machine id")); return true; }
    std::int64_t after = 0;
    if (!r.query.value("after").empty() && !updraft::base::Text::toInt64(r.query.value("after"), &after)) { s->sendJson(400, message(false, "after must be a number")); return true; }
    auto out = parts[1] == "machines" ? m_commands->machines(parts[0]) : parts[1] == "script" ? m_commands->script(parts[0]) : m_commands->output(parts[0], machine, after);
    if (!out) { s->sendJson(404, message(false, "unknown command")); return true; }
    s->sendJson(200, out->set("ok", true));
    return true;
}

// /admin/machines/<id>/installs and /admin/machines/<id>/installs/<log>/output?after=
bool FleetServer::handleInstallLogs(const ResponderPtr &s, const Request &r)
{
    const std::vector<std::string> parts = updraft::base::Text::split(r.path.substr(std::string("/admin/machines/").size()), '/');
    const bool list = parts.size() == 2 && parts[1] == "installs", output = parts.size() == 4 && parts[1] == "installs" && parts[3] == "output";
    if ((!list && !output) || !FleetFields::machineId(parts[0])) return false;
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    if (r.method != "GET") { s->sendJson(405, message(false, "use GET")); return true; }
    std::int64_t after = 0;
    if (!r.query.value("after").empty() && !updraft::base::Text::toInt64(r.query.value("after"), &after)) { s->sendJson(400, message(false, "after must be a number")); return true; }
    auto out = list ? std::optional<Json>(m_commands->installs(parts[0])) : m_commands->installOutput(parts[0], parts[2], after);
    if (!out) { s->sendJson(404, message(false, "unknown install log")); return true; }
    s->sendJson(200, out->set("ok", true));
    return true;
}

bool FleetServer::handleCommands(const ResponderPtr &s, const Request &r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    const auto now = Time::now();
    if (r.method == "GET") {
        Json out = m_commands->list(now);
        s->sendJson(200, out.set("ok", true));
        return true;
    }
    if (r.method != "POST") { s->sendJson(405, message(false, "use GET or POST")); return true; }
    std::string id;
    const std::string why = m_commands->enqueue(r.body, now, &id);
    if (!why.empty()) { s->sendJson(400, message(false, why)); return true; }
    Json ok;
    s->sendJson(200, ok.set("id", id).set("ok", true));
    return true;
}
