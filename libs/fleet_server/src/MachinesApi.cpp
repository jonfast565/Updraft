#include "MachinesApi.h"

#include "FleetFields.h"
#include "FleetSummary.h"
#include "MachineSorting.h"
#include "Replies.h"
#include "updraft/base/Crypto.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"

#include <cstdlib>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

bool MachinesApi::handle(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    return enrollment(s, r, caller) || care(s, r, caller) || assignments(s, r, caller) || sorting(s, r, caller) ||
           (r.path == "/admin/fleet" ? fleet(s, r) : stock(s, r, caller));
}

// Who may join, and which key each machine has (MachineRegister.h).
bool MachinesApi::enrollment(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    static const std::string codes = "/admin/enrollment/codes";
    static const std::string machines = "/admin/machines/";
    const auto body = r.method == "POST" ? HttpServer::parseObject(r.body).value_or(Json()) : Json();
    const auto now = Time::now();
    std::optional<ServerApprover::Answer> answer;

    if (r.path == "/admin/enrollment")
    {
        answer = m_around.enrollments.list(now);

        if (!caller.readsScripts())
        {
            answer->body.erase("codes"); // a key for running commands needs the machines' keys alone
        }

        if (m_around.oldPort())
        {
            const auto me = m_around.approver.present();

            answer->body.set("old_port", std::int64_t(m_around.oldPort())); // where a console sends old systems
            answer->body.set("server", Json().set("account", me.account).set("key", Crypto::toBase64(me.key)));
        }
    }
    else if (r.path == codes)
    {
        answer = m_around.enrollments.addCode(body, caller.label(), now);
    }
    else if (r.path.starts_with(codes + '/'))
    {
        answer = m_around.enrollments.removeCode(r.path.substr(codes.size() + 1), now);
    }
    else if (r.method == "POST" && r.path.starts_with(machines))
    {
        const std::string rest = r.path.substr(machines.size());
        const std::string machine = rest.substr(0, rest.find('/'));
        const std::string what = rest.substr(std::min(rest.size(), machine.size() + 1));

        if (what == "vouch")
        {
            answer = m_around.enrollments.vouch(machine, body, now);
        }

        // Whoever joins under this id next gets a certificate that the server signs, and what this machine was to get.
        const MayApprove approves = m_around.accounts.mayApprove(caller);
        if (what == "access" && body["access"].asString() == "again" && !approves.why.empty())
        {
            answer = { 403, Json(approves.hint).set("message", approves.why).set("ok", false) };
        }
        else if (what == "access")
        {
            answer = m_around.enrollments.access(machine, body, now);
        }

        if (what == "access")
        {
            m_around.live.machineChanged();
        }
    }

    return Replies::send(s, answer);
}

// Tags and notes of machines, and what else looks after them. Tags can decide who gets which software.
bool MachinesApi::care(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (!m_around.care.handle(s, r, { caller.label(), m_around.accounts.mayApprove(caller) }))
    {
        return false;
    }

    if (r.method != "GET")
    {
        followAssignments();
    }

    return true;
}

// The machines are told by their settings, which the server signs when they ask for them.
bool MachinesApi::assignments(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (!Assignments::owns(r.path))
    {
        return false;
    }

    const auto body = r.method == "GET" ? Json() : HttpServer::parseObject(r.body).value_or(Json());
    const auto handle = m_around.assignments.handle(r.method, r.path, body, caller.label(), Time::now());

    if (r.method != "GET" && handle.status == 200 && r.path != "/admin/assignments/preview")
    {
        m_around.live.changed({ "assignments" });
        m_around.live.settingsChanged();
    }

    return Replies::send(s, handle);
}

void MachinesApi::followAssignments()
{
    if (!m_around.assignments.tick(Time::now()))
    {
        return;
    }

    m_around.live.changed({ "assignments" });
    m_around.live.settingsChanged();
}

// What the machines are sorted by. Their settings follow from it.
bool MachinesApi::sorting(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (!MachineSorting::owns(r.path))
    {
        return false;
    }

    const bool read = r.method == "GET";
    const auto body = read ? Json() : HttpServer::parseObject(r.body).value_or(Json());
    const auto handle =
        MachineSorting(m_around.db, m_around.audit)
            .handle(r.method, r.path, body, caller.label(), read ? std::set<std::string>() : m_around.machines.known(),
                    m_around.accounts.mayApprove(caller), Time::now());

    if (!read && handle.status == 200)
    {
        m_around.live.changed({ "machines", "compliance", "sorting" });
        m_around.alerts.lookAgain();
        followAssignments();
        m_around.live.settingsChanged();
    }

    return Replies::send(s, handle);
}

bool MachinesApi::changeRules(const ResponderPtr& responder, const Request& request)
{
    const auto object = HttpServer::parseObject(request.body);
    std::string why;
    const Json before = m_around.machines.rules().asJson();
    const auto exceptions = ExceptionStore(m_around.db).all();

    if (!object || !(*object)["rules"].isArray() || !m_around.machines.rules().set((*object)["rules"], &why))
    {
        const std::string reason = why.empty() ? "expected {\"rules\":[...]}" : why;

        m_around.audit.rulesRefused(reason, Time::now());
        responder->sendJson(400, Replies::message(false, reason));
        return false;
    }

    m_around.audit.rulesChanged(before, m_around.machines.rules().asJson(), Time::now());
    m_around.care.noteEnded(exceptions, Time::now());
    m_around.live.changed({ "rules", "compliance", "machines" });
    m_around.alerts.lookAgain();
    return true;
}

// The console API. Returns false for paths it does not own (the caller then answers 404).
bool MachinesApi::stock(const ResponderPtr& responder, const Request& request, const Caller& caller)
{
    static const std::string machinePrefix = "/admin/machines/";
    const bool machinePath =
        request.path.starts_with(machinePrefix) && FleetFields::machineId(request.path.substr(machinePrefix.size()));
    const bool known = request.path == "/admin/machines" || request.path == "/admin/rules" ||
                       request.path == "/admin/compliance" || machinePath;
    if (!known)
    {
        return false;
    }

    const bool put = request.method == "PUT";

    if (request.method != "GET" && !(put && request.path == "/admin/rules"))
    {
        responder->sendJson(405, Replies::message(false, "method not allowed"));
        return true;
    }

    if (put && !changeRules(responder, request))
    {
        return true; // it has its answer
    }

    if (request.path == "/admin/machines" && request.query.has("where"))
    {
        return search(responder, request);
    }

    bool found = true;
    Json out = adminView(request, caller, &found);

    if (!found)
    {
        responder->sendJson(404, Replies::message(false, "unknown machine"));
        return true;
    }

    responder->sendJson(200, out.set("ok", true));
    return true;
}

// /admin/machines?where=: the condition comes back as "where", so a caller can tell this server understood it.
bool MachinesApi::search(const ResponderPtr& s, const Request& r) const
{
    const std::string where = r.query.value("where");
    const auto search = updraft::fleet::RuleLanguage::parseCondition(where);

    if (!search.ok())
    {
        s->sendJson(400, Replies::message(false, search.problem()));
        return true;
    }

    const Json found = m_around.machines.matching(search.expr, Time::now());

    s->sendJson(200, withLines(found).set("undetermined", found["undetermined"]).set("where", where).set("ok", true));
    return true;
}

// Which machines can be reached at once, and how ("live": "websocket", "sse" or "poll").
Json MachinesApi::withLines(const Json& machines) const
{
    Json list = Json::Array{};

    for (Json m : machines["machines"].array())
    {
        if (const std::string transport = m_around.live.transportOf(m["id"].asString()); !transport.empty())
        {
            m.set("live", transport);
        }

        list.push(std::move(m));
    }

    return Json().set("machines", std::move(list));
}

Json MachinesApi::adminView(const Request& r, const Caller& caller, bool* found) const
{
    const auto now = Time::now();

    if (r.path == "/admin/machines")
    {
        return withLines(m_around.machines.machines(now, r.query.value("facts") == "1"));
    }

    if (r.path == "/admin/compliance")
    {
        return m_around.machines.compliance(now);
    }

    if (r.path == "/admin/rules")
    {
        // a fix is script text, which is not for viewers
        return caller.readsScripts() ? m_around.machines.rules().asJson()
                                     : updraft::fleet::RuleParser::withoutScripts(m_around.machines.rules().asJson());
    }

    const std::string id = r.path.substr(std::string("/admin/machines/").size());
    const std::string metric = r.query.value("history");
    Json out = metric.empty() ? m_around.machines.machine(id, now) : m_around.machines.history(id, metric);
    *found = !out.isNull();

    return out;
}

// A number of days (surrounding spaces allowed, a sign allowed); 7 when it is not a number.
int MachinesApi::staleDays(const std::string& text)
{
    const char* begin = text.c_str();
    char* end = nullptr;
    const long result = std::strtol(begin, &end, 10);

    while (end && *end == ' ')
    {
        ++end;
    }

    const bool ok = end != begin && end && *end == '\0' && result >= INT32_MIN && result <= INT32_MAX;

    return ok ? int(result) : 7;
}

bool MachinesApi::fleet(const ResponderPtr& s, const Request& r)
{
    if (!Replies::isGet(s, r))
    {
        return true;
    }

    const FleetSummary::Filter filter
    {
        r.query.value("product"),
        r.query.value("channel"),
        staleDays(r.query.value("stale_days"))
    };

    Json out = FleetSummary(m_around.db).build(filter, Time::now());

    if (RetentionPolicy::limited(m_around.retention.reportsDays))
    {
        out.set("reports_kept_days", *m_around.retention.reportsDays);
    }

    s->sendJson(200, out.set("ok", true));
    return true;
}
