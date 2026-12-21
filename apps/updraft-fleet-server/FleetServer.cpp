#include "FleetServer.h"

#include "FleetFields.h"
#include "RolloutResults.h"
#include "updraft/base/Text.h"

#include <cstdlib>

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

FleetServer::FleetServer(Options o) : m_opt(std::move(o)) {}

FleetServer::~FleetServer()
{
    m_http.reset();
    m_housekeeper.reset();   // stops its thread, then writes what the record still owes
    m_audit.reset();
    m_export.reset();
    m_retention.reset();
    m_removed.reset();
    m_reports.reset();
    m_machines.reset();
    m_pending.reset();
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
    if (const std::string why = AuditExport::problem(m_opt.auditExport); !why.empty()) {
        if (err) *err = why;
        return false;
    }
    if (!openStores(err)) return false;
    if (m_opt.auditExport.on()) {
        m_export = std::make_unique<AuditExport>(m_opt.auditExport);
        m_audit->setSink([this](const updraft::fleet::AuditEntry &e) { m_export->offer(e); });
        m_export->start();
    }
    m_http = std::make_unique<HttpServer>(m_opt.http, [this](const ResponderPtr &s, const Request &r) { handle(s, r); });
    if (!m_http->start(err)) return false;
    m_housekeeper = std::make_unique<Housekeeper>(m_dbLock, *m_retention, *m_audit, m_export.get());
    m_housekeeper->start();
    return true;
}

bool FleetServer::openStores(std::string *err)
{
    std::string url = m_opt.dbUrl;
    if (url.empty()) url = m_opt.dataFile.empty() ? "sqlite::memory:" : "sqlite://" + m_opt.dataFile;
    m_db = updraft::db::Database::open(url, err);
    if (!m_db) return false;
    Retention::prepareStorage(*m_db);
    m_machines = std::make_unique<MachineStore>(*m_db);
    m_commands = std::make_unique<CommandQueue>(*m_db);
    m_pending = std::make_unique<PendingCommands>(*m_db, *m_commands);
    m_reports = std::make_unique<ReportStore>(*m_db, *m_machines, *m_commands);
    m_removed = std::make_unique<RemovedData>(*m_db, m_opt.retention);
    m_retention = std::make_unique<Retention>(*m_db, m_opt.retention);
    m_audit = std::make_unique<AuditLog>(*m_db, m_opt.publisherKeys);
    return m_reports->createTables(err) && m_machines->createTables(err) && m_commands->createTables(err) && m_pending->createTables(err) && m_audit->createTables(err) && m_retention->createTables(err);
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
    std::lock_guard lock(m_dbLock);
    noteRefusal(r);
    if (r.path == "/v1/report") return handleReport(s, r);
    if (r.path == "/admin/audit") return handleAudit(s, r);
    if (r.path.rfind("/admin/", 0) == 0 && r.path != "/admin/fleet" && handleAdmin(s, r)) return;
    if (r.path == "/admin/fleet") return handleFleet(s, r);
    s->sendJson(404, message(false, "not found"));
}

// Requests the handlers below turn away for their token, in one place.
void FleetServer::noteRefusal(const Request &r)
{
    const bool admin = r.path.rfind("/admin/", 0) == 0, report = r.path == "/v1/report";
    if (admin && !HttpServer::bearerMatches(r, m_opt.adminToken)) m_audit->requestRefused(AuditLog::Refusal::AdminToken, r.path, m_opt.adminToken.empty() ? "the admin API is off" : "wrong or missing admin token", Time::now());
    if (report && !m_opt.reportToken.empty() && !HttpServer::bearerMatches(r, m_opt.reportToken)) m_audit->requestRefused(AuditLog::Refusal::ReportToken, r.path, "wrong or missing report token", Time::now());
}

// GET /admin/audit?after=N&limit=M
void FleetServer::handleAudit(const ResponderPtr &s, const Request &r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) return s->sendJson(401, message(false, "admin token required"));
    if (r.method != "GET") return s->sendJson(405, message(false, "use GET"));
    std::string why;
    const auto q = updraft::fleet::AuditQuery::parse(r.query.value("after"), r.query.value("limit"), &why);
    if (!q) return s->sendJson(400, message(false, why));
    auto page = m_audit->page(*q);
    if (!page) return s->sendJson(500, message(false, "the server could not read its record"));
    page->keptDays = m_opt.retention.auditDays.value_or(0);
    Json out = page->toJson();
    s->sendJson(200, out.set("ok", true));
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
    int late = 0;   // about something the sweep removed: accepted, so the agent stops sending it, and not stored
    const Json current = m_removed->withoutLate(reports, &late);
    answer.set("accepted", m_reports->store(current, Time::now()) + late);
    const std::string &machine = (*o)["machine"].asString();
    if (!machine.empty()) {
        std::vector<std::string> groups;
        for (const Json &g : (*o)["host_groups"].array()) groups.push_back(g.asString());
        answer.set("commands", m_commands->deliverable(machine, groups, CommandQueue::Seen::of(*o), Time::now()));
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
    if (RetentionPolicy::limited(m_opt.retention.reportsDays)) out.set("reports_kept_days", *m_opt.retention.reportsDays);
    s->sendJson(200, out.set("ok", true));
}

// The console API. Returns false for paths it does not own (the caller then answers 404).
bool FleetServer::handleAdmin(const ResponderPtr &s, const Request &r)
{
    static const std::string machinePrefix = "/admin/machines/";
    if (r.path == "/admin/commands") return handleCommands(s, r);
    if (r.path == "/admin/pending" || r.path.rfind("/admin/pending/", 0) == 0) return handlePending(s, r);
    if (r.path == "/admin/jobs") return handleJobs(s, r);
    if (r.path == "/admin/rollout") return handleRollout(s, r);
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
        const Json before = m_machines->rules();
        if (!o || !(*o)["rules"].isArray() || !m_machines->setRules((*o)["rules"], &why)) {
            const std::string reason = why.empty() ? "expected {\"rules\":[...]}" : why;
            m_audit->rulesRefused(reason, Time::now());
            s->sendJson(400, message(false, reason));
            return true;
        }
        m_audit->rulesChanged(before, m_machines->rules(), Time::now());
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
    m_removed->annotateJobs(&out);
    s->sendJson(200, out.set("ok", true));
    return true;
}

// /admin/rollout?product=&version=&after= or ?commands=a,b
bool FleetServer::handleRollout(const ResponderPtr &s, const Request &r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    if (r.method != "GET") { s->sendJson(405, message(false, "use GET")); return true; }
    const std::string product = r.query.value("product"), version = r.query.value("version"), commands = r.query.value("commands");
    std::int64_t after = 0;
    if (!r.query.value("after").empty() && !updraft::base::Text::toInt64(r.query.value("after"), &after)) { s->sendJson(400, message(false, "after must be a number")); return true; }
    const std::vector<std::string> ids = commands.empty() ? std::vector<std::string>() : updraft::base::Text::split(commands, ',');
    if (ids.size() > RolloutResults::kMaxCommands || product.empty() != version.empty()) { s->sendJson(400, message(false, "expected product and version, or at most 100 commands")); return true; }
    const RolloutResults results(*m_db);
    Json out = product.empty() ? results.commands(ids, Time::now()) : results.version(product, version, after, Time::now());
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
    if (out && parts[1] != "machines") m_audit->read(parts[1] + "-read", parts[0], parts[1] == "output" ? machine : std::string(), Time::now());
    if (!out) out = m_removed->commandAnswer(parts[0]);
    if (!out) { s->sendJson(404, message(false, "unknown command")); return true; }
    if (parts[1] == "machines") m_removed->annotateMachines(parts[0], &*out);
    if (parts[1] == "output") m_removed->annotateOutput(parts[0], machine, &*out);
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
    if (out && output) m_audit->read("install-log-read", parts[2], parts[0], Time::now());
    if (!out) out = m_removed->installAnswer(parts[0], parts[2]);
    if (!out) { s->sendJson(404, message(false, "unknown install log")); return true; }
    if (list) m_removed->annotateInstalls(parts[0], &*out);
    if (output) m_removed->annotateOutput(parts[2], parts[0], &*out);
    s->sendJson(200, out->set("ok", true));
    return true;
}

// /admin/pending, /admin/pending/<id>/cosign and /admin/pending/<id>/decline
bool FleetServer::handlePending(const ResponderPtr &s, const Request &r)
{
    const std::vector<std::string> parts = updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const bool one = parts.size() == 3 && (parts[2] == "cosign" || parts[2] == "decline");
    if (parts.size() != 1 && !one) return false;
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    const auto now = Time::now();
    if (!one && r.method == "GET") {
        Json out = m_pending->list(now);
        s->sendJson(200, out.set("ok", true));
        return true;
    }
    if (r.method != "POST") { s->sendJson(405, message(false, one ? "use POST" : "use GET or POST")); return true; }
    if (one && parts[2] == "decline") {
        const std::string declined = m_pending->envelope(parts[1]);
        const bool gone = m_pending->decline(parts[1]);
        if (gone) m_audit->command("command-declined", declined, {}, now);
        s->sendJson(gone ? 200 : 404, message(gone, gone ? "declined" : "no such command is waiting"));
        return true;
    }
    const auto body = HttpServer::parseObject(r.body);
    std::string id = one ? parts[1] : std::string();
    const std::string waiting = one ? m_pending->envelope(id) : std::string();
    const std::string why = !body ? "expected a JSON object" : one ? m_pending->cosign(id, *body, now) : m_pending->add(*body, now, &id);
    if (!why.empty()) { m_audit->commandRefused(why, now); s->sendJson(400, message(false, why)); return true; }
    m_audit->command(one ? "command-cosigned" : "command-waiting", one ? waiting : m_pending->envelope(id), one ? (*body)["key"].asString() : std::string(), now);
    s->sendJson(200, Json().set("id", id).set("ok", true));
    return true;
}

bool FleetServer::handleCommands(const ResponderPtr &s, const Request &r)
{
    if (!HttpServer::bearerMatches(r, m_opt.adminToken)) { s->sendJson(401, message(false, "admin token required")); return true; }
    const auto now = Time::now();
    if (r.method == "GET") {
        Json out = m_commands->list(now);
        if (RetentionPolicy::limited(m_opt.retention.commandsDays)) out.set("kept_days", *m_opt.retention.commandsDays);
        s->sendJson(200, out.set("ok", true));
        return true;
    }
    if (r.method != "POST") { s->sendJson(405, message(false, "use GET or POST")); return true; }
    std::string id;
    const std::string why = m_commands->enqueue(r.body, now, &id);
    if (!why.empty()) { m_audit->commandRefused(why, now); s->sendJson(400, message(false, why)); return true; }
    m_audit->commandPushed(r.body, now);
    Json ok;
    s->sendJson(200, ok.set("id", id).set("ok", true));
    return true;
}
