#include "FleetCare.h"

#include "Assignments.h"
#include "ComplianceHistory.h"
#include "FleetFields.h"
#include "ForgottenMachines.h"
#include "MachineAbout.h"
#include "MachineChanges.h"
#include "MachineSorting.h"
#include "SoftwareStore.h"
#include "WakeStore.h"

#include "updraft/accounts/EndpointTable.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/AuditEntry.h"

#include <algorithm>

using updraft::base::Text;
using updraft::base::Time;
using updraft::http::HttpServer;

bool FleetCare::handle(const ResponderPtr& s, const Request& r, const By& who) const
{
    using Handler = void (FleetCare::*)(const ResponderPtr&, const Request&, const By&) const;

    struct Route
    {
        const char* method;
        const char* pattern;
        Handler handler;
    };

    static const Route routes[] =
    {
        {
            "PUT",
            "/admin/machines/*/about",
            &FleetCare::about
        },
        {
            "DELETE",
            "/admin/machines/*",
            &FleetCare::forget
        },
        {
            "POST",
            "/admin/tags",
            &FleetCare::tags
        },
        {
            "GET",
            "/admin/wake",
            &FleetCare::wake
        },
        {
            "GET",
            "/admin/software-requests",
            &FleetCare::softwareRequests
        },
        {
            "GET",
            "/admin/compliance/history",
            &FleetCare::history
        },
        {
            "GET",
            "/admin/changes",
            &FleetCare::changes
        },
        {
            "GET",
            "/admin/exceptions",
            &FleetCare::exceptions
        },
        {
            "PUT",
            "/admin/exceptions/*/*",
            &FleetCare::except
        },
        {
            "DELETE",
            "/admin/exceptions/*/*",
            &FleetCare::endException
        },
    };

    for (const Route& route : routes)
    {
        if (r.method != route.method || !updraft::accounts::EndpointTable::matches(route.pattern, r.path))
        {
            continue;
        }

        (this->*route.handler)(s, r, who);
        return true;
    }

    return false;
}

std::string FleetCare::machineIn(const std::string& path)
{
    const auto parts = Text::split(path, '/'); // "", admin, machines, <id>, ...

    return parts.size() > 3 ? parts[3] : std::string();
}

void FleetCare::refuse(const ResponderPtr& s, const Request& r, int status, const std::string& why, Json extra) const
{
    m_audit.requestRefused(AuditLog::Refusal::Admin, r.path, why, Time::now());
    s->sendJson(status, extra.set("message", why).set("ok", false));
}

void FleetCare::answer(const ResponderPtr& s, Json body)
{
    s->sendJson(200, body.set("ok", true));
}

void FleetCare::about(const ResponderPtr& s, const Request& r, const By& who) const
{
    const auto body = HttpServer::parseObject(r.body);

    if (!body)
    {
        return refuse(s, r, 400, "expected {\"tags\":[...], \"note\":\"...\"}");
    }

    changeAbout(s, r, { machineIn(r.path) }, *body, who);
}

void FleetCare::tags(const ResponderPtr& s, const Request& r, const By& who) const
{
    const auto body = HttpServer::parseObject(r.body);

    if (!body || (*body)["machines"].size() == 0)
    {
        return refuse(s, r, 400, "expected {\"machines\":[...], \"add\":[...], \"remove\":[...]}");
    }

    if (body->contains("tags") || body->contains("note"))
    {
        return refuse(s, r, 400, "tags of several machines are added or removed, not replaced");
    }

    std::vector<std::string> machines;

    for (const Json& m : (*body)["machines"].array())
    {
        machines.push_back(m.asString());
    }

    if (machines.size() > MachineAbout::kMaxMachines)
    {
        return refuse(s, r, 400, "at most 1000 machines at once");
    }

    changeAbout(s, r, machines, *body, who);
}

// Only one that is offline: any other would be back within minutes, without its tags and exceptions.
bool FleetCare::steered(const std::string& machine) const
{
    const auto tags = MachineAbout(m_db).all(machine)[machine].tags;
    const auto categories = MachineSorting::categories(m_db);
    const auto steering = Assignments::steering(m_db, MachineSorting::groups(m_db)).tags;

    const auto matches = [&](const std::string& t)
    {
        return steering.contains(t) || categories.value(t) != nullptr;
    };

    return std::ranges::any_of(tags, matches);
}

void FleetCare::forget(const ResponderPtr& s, const Request& r, const By& who) const
{
    const std::string id = machineIn(r.path);
    const auto now = Time::now();
    const Json machine = m_machines.machine(id, now);

    const bool joined = m_db.queryRow("SELECT machine FROM enrolled_machines WHERE machine = ?", { id })
                            .has_value(); // it may never have reported
    if (machine.isNull() && !joined)
    {
        return refuse(s, r, 404, "unknown machine");
    }

    const std::string& presence = machine["presence"].asString();
    if (presence == "Online" || presence == "Stale")
    {
        return refuse(s, r, 409, "only a machine that is offline can be forgotten");
    }

    // Its tags go, too. Without them it may get other settings and software when it joins again.
    if (!who.approves.may && steered(id))
    {
        return refuse(s, r, 403,
                      who.approves.refusal("its tags decide which settings and software it gets. An admin forgets it."),
                      who.approves.hint);
    }

    const auto exceptions = ExceptionStore(m_db).all();

    if (!ForgottenMachines(m_db).forget(id, now))
    {
        return refuse(s, r, 500, "the server could not remove it");
    }

    for (const auto& [key, e] : exceptions)
    {
        if (e.machine == id)
        {
            ended(e, "the machine was forgotten", now);
        }
    }

    m_audit.changed("machine-forgotten", id, Json(Json::Object{}), now);
    m_changed({ "machines", "compliance", "fleet" });
    answer(s);
}

void FleetCare::wake(const ResponderPtr& s, const Request& r, const By&) const
{
    const auto ids = Text::split(r.query.value("machines"), ',');

    if (ids.empty() || ids[0].empty() || ids.size() > MachineAbout::kMaxMachines)
    {
        return refuse(s, r, 400, "expected ?machines=<id>,<id>");
    }

    answer(s, WakeStore(m_db).plan(ids, m_machines.machines(Time::now())["machines"]));
}

void FleetCare::softwareRequests(const ResponderPtr& s, const Request&, const By&) const
{
    answer(s, Json().set("requests", SoftwareStore(m_db).requests()));
}

void FleetCare::changes(const ResponderPtr& s, const Request& r, const By&) const
{
    const std::string machine = r.query.value("machine");
    const std::string from = r.query.value("before");
    const std::string most = r.query.value("limit");
    std::int64_t before = 0;
    std::int64_t limit = MachineChanges::kPage;

    if ((!from.empty() && (!Text::toInt64(from, &before) || before < 1)) ||
        (!most.empty() && (!Text::toInt64(most, &limit) || limit < 1 || limit > MachineChanges::kMaxPage)))
    {
        return refuse(s, r, 400, "expected ?machine=<id>&before=<number>&limit=<1 to 1000>");
    }

    if (!machine.empty() && !FleetFields::machineId(machine))
    {
        return refuse(s, r, 400, "that is no machine");
    }

    bool more = false;
    Json list = MachineChanges(m_db).list(machine, before, int(limit), &more);
    Json out = Json::Array{};
    std::map<std::string, std::string> names;

    if (list.size() > 0)
    {
        for (const MachineStore::Contact& c : m_machines.contacts())
        {
            names[c.id] = c.name;
        }
    }

    for (Json c : list.array())
    {
        out.push(c.set("name", names.contains(c["machine"].asString()) ? names[c["machine"].asString()]
                                                                       : c["machine"].asString().substr(0, 12)));
    }

    answer(s, Json().set("changes", std::move(out)).set("more", more).set("kept_days", m_changesDays));
}

void FleetCare::exceptions(const ResponderPtr& s, const Request&, const By&) const
{
    Json list = Json::Array{};

    for (const auto& [key, e] : ExceptionStore(m_db).inForce(Time::now()))
    {
        list.push(Json()
                      .set("rule", e.rule)
                      .set("machine", e.machine)
                      .set("reason", e.reason)
                      .set("until", e.until)
                      .set("by", e.by)
                      .set("at", e.at));
    }

    answer(s, Json().set("exceptions", std::move(list)));
}

void FleetCare::except(const ResponderPtr& s, const Request& r, const By& who) const
{
    const auto parts = Text::split(r.path, '/'); // "", admin, exceptions, <rule>, <machine>
    const auto body = HttpServer::parseObject(r.body);
    std::string why;
    updraft::fleet::RuleException exception;

    if (!updraft::fleet::RuleException::read(body ? *body : Json(), Time::now(), &exception, &why))
    {
        return refuse(s, r, 400, why);
    }

    exception.rule = parts[3];
    exception.machine = parts[4];

    if (!m_machines.rules().has(exception.rule))
    {
        return refuse(s, r, 404, "unknown rule");
    }

    if (!m_machines.known().contains(exception.machine))
    {
        return refuse(s, r, 404, "unknown machine");
    }

    exception.by = updraft::fleet::AuditEntry::clean(who.name, 128);
    exception.at = Time::toIso(Time::now());

    if (!ExceptionStore(m_db).save(exception, &why))
    {
        return refuse(s, r, 400, why);
    }

    m_audit.changed("exception-made", exception.rule,
                    Json().set("machine", exception.machine).set("until", exception.until), Time::now());
    m_changed({ "compliance", "machines" });
    answer(s);
}

void FleetCare::endException(const ResponderPtr& s, const Request& r, const By&) const
{
    const auto parts = Text::split(r.path, '/');

    if (!ExceptionStore(m_db).remove(parts[3], parts[4]))
    {
        return refuse(s, r, 404, "no such exception");
    }

    ended({ parts[3], parts[4], {}, {}, {}, {} }, "ended by hand", Time::now());
    answer(s);
}

void FleetCare::ended(const updraft::fleet::RuleException& e, const std::string& why,
                      updraft::base::TimePoint now) const
{
    m_audit.changed("exception-ended", e.rule, Json().set("machine", e.machine).set("reason", why), now);
    m_changed({ "compliance", "machines" });
}

void FleetCare::noteEnded(const ExceptionStore::Map& before, updraft::base::TimePoint now) const
{
    const auto left = ExceptionStore(m_db).all();
    for (const auto& [key, e] : before)
    {
        if (!left.contains(key))
        {
            ended(e, "the rule changed", now);
        }
    }
}

void FleetCare::tick(updraft::base::TimePoint now)
{
    for (const auto& e : ExceptionStore(m_db).takeEnded(now))
    {
        ended(e, "its time is up", now);
    }

    if (now - m_counted < ComplianceHistory::kEvery)
    {
        return;
    }

    if (ComplianceHistory(m_db).note(m_machines.compliance(now), now))
    {
        m_counted = now;
    }
}

void FleetCare::history(const ResponderPtr& s, const Request& r, const By&) const
{
    const std::string rule = r.query.value("rule");

    if (!rule.empty() && !m_machines.rules().has(rule))
    {
        return refuse(s, r, 404, "unknown rule");
    }

    answer(s, ComplianceHistory(m_db).read(rule, m_machines.rules().asJson()));
}

std::optional<std::string> FleetCare::steeringTag(const std::vector<std::string>& machines,
                                                  const MachineAbout::Change& change) const
{
    const auto steering = Assignments::steering(m_db, MachineSorting::groups(m_db)).tags;
    for (const std::string& tag : MachineAbout(m_db).touched(machines, change))
    {
        if (steering.contains(tag))
        {
            return tag;
        }
    }

    return std::nullopt;
}

void FleetCare::changeAbout(const ResponderPtr& responder, const Request& request,
                            const std::vector<std::string>& machines, const Json& body, const By& who) const
{
    std::string why;
    const auto change = MachineAbout::Change::parse(body, &why);

    if (!change)
    {
        return refuse(responder, request, 400, why);
    }

    const auto known = m_machines.known();
    for (const std::string& id : machines)
    {
        if (!known.contains(id))
        {
            return refuse(responder, request, 404, "unknown machine");
        }
    }

    if (const auto tag = who.approves.may ? std::nullopt : steeringTag(machines, *change))
    {
        return refuse(responder, request, 403, who.approves.refusal(Assignments::steeringRefusal(*tag)),
                      who.approves.hint);
    }

    if (!MachineAbout(m_db).change(machines, *change, MachineSorting::categories(m_db), who.name, Time::now(), &why))
    {
        return refuse(responder, request, 400, why);
    }

    m_audit.changed("tags-changed", machines.size() == 1 ? machines[0] : std::string(),
                    change->summary().set("machines", std::int64_t(machines.size())), Time::now());
    m_changed({ "machines", "compliance" });
    answer(responder);
}
