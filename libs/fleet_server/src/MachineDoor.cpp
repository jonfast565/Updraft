#include "MachineDoor.h"

#include "AbilityStore.h"
#include "HelpStore.h"
#include "Replies.h"

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

// Everything a machine sends but its first request is signed with its key: what it may do depends on who it is.
bool MachineDoor::handle(const ResponderPtr& s, const Request& r)
{
    const bool mine = r.path == "/v1/report" || r.path == "/v1/live" || r.path == "/v1/renew";
    if (!mine && r.path != "/v1/enroll")
    {
        return false;
    }

    if (r.method != "POST" && r.path != "/v1/live")
    {
        s->sendJson(405, Replies::message(false, "use POST"));
        return true;
    }

    if (r.path != "/v1/live")
    {
        return Replies::send(s, answer(r));
    }

    const auto who = m_around.enrollments.admit(r, Time::now());

    if (who.machine.empty())
    {
        return Replies::send(s, who.answer);
    }

    m_around.live.serveAgent(s, r, who.machine);
    return true;
}

ServerApprover::Answer MachineDoor::answer(const Request& r)
{
    const auto now = Time::now();

    const auto body = [&r]
    {
        return HttpServer::parseObject(r.body).value_or(Json());
    };

    if (r.path == "/v1/enroll")
    {
        return m_around.enrollments.enroll(body(), now);
    }

    const auto who = m_around.enrollments.admit(r, now);

    if (who.machine.empty())
    {
        return who.answer;
    }

    return r.path == "/v1/renew" ? m_around.enrollments.renew(who.machine, body(), now) : takeReport(r, who.machine);
}

ServerApprover::Answer MachineDoor::takeReport(const Request& r, const std::string& machine)
{
    const auto object = HttpServer::parseObject(r.body);

    if (!object || !(*object)["reports"].isArray())
    {
        return { 400, Replies::message(false, "expected {\"reports\":[...]}") };
    }

    if ((*object)["reports"].size() > 100)
    {
        return { 413, Replies::message(false, "at most 100 reports per request") };
    }

    if (m_around.took)
    {
        m_around.took(r.body);
    }

    Json answer = takeReports(machine, *object).set("ok", true);

    m_around.alerts.heard(machine, Time::now());

    if (!r.client.loopback)
    {
        m_around.machines.reports().seenFrom(machine, r.client.address, Time::toIso(Time::now()));
    }

    m_around.live.reported(machine, *object);
    return { 200, std::move(answer) };
}

// A machine speaks for itself only: what it says about another one is left out, like anything malformed.
Json MachineDoor::takeReports(const std::string& machine, const Json& sent)
{
    Json answer;
    Json reports = Json::Array{};

    for (const Json& one : sent["reports"].array())
    {
        if (one["machine"].asString() == machine)
        {
            reports.push(one);
        }
    }

    int late = 0; // about something the sweep removed: accepted, so the agent stops sending it, and not stored
    const Json current = m_around.removed.withoutLate(reports, &late);

    answer.set("accepted", m_around.reports.store(current, Time::now()) + late);

    if (sent["machine"].asString() == machine)
    {
        answerFor(machine, sent, &answer);
    }

    if (sent["trust_seen"].isString())
    {
        if (Json trust = m_around.updates.trustAfter(sent["trust_seen"].asString()); !trust.isNull())
        {
            answer.set("trust", std::move(trust));
        }
    }

    if (const std::string fresh = m_around.enrollments.freshCertificate(machine, Time::now()); !fresh.empty())
    {
        answer.set("certificate", fresh);
    }

    return answer;
}

// What the machine gets when it speaks for itself: its settings, its commands and what goes with them.
void MachineDoor::answerFor(const std::string& machine, const Json& sent, Json* answer)
{
    std::vector<std::string> groups;

    if (!MachineReports::validGroups(sent["host_groups"], &groups))
    {
        groups.clear();
    }

    AbilityStore(m_around.db).store(machine, sent["lacks"]);

    const Json& seen = sent["settings_seen"];
    if (Json settings = seen.isObject() ? m_around.settings.forMachine(machine, groups, seen, Time::now()) : Json();
        !settings.isNull())
    {
        answer->set("settings", std::move(settings));
    }

    const Json commands =
        sent["commands"].isBool() && !sent["commands"].asBool()
            ? Json(Json::Array{})
            : m_around.commands.deliverable(machine, groups, CommandQueue::Seen::of(sent), Time::now());
    Json tickets = ticketsFor(commands);

    answer->set("commands", commands).set("advice", m_around.machines.advice(machine, Time::now()).toJson());

    if (sent["help_seen"].isString())
    {
        answer->set("help", HelpStore(m_around.db).states(machine));
    }

    if (tickets.size() > 0)
    {
        answer->set("tickets", std::move(tickets));
    }
}

Json MachineDoor::ticketsFor(const Json& commands)
{
    Json tickets = Json::Object{};

    for (const Json& envelope : commands.array())
    {
        std::string why;
        const auto command = CommandQueue::open(envelope.dump(), &why);
        const auto* grant = command ? command->sessionGrant() : nullptr;
        if (const std::string ticket = grant ? m_around.desk.machineTicket(grant->session) : std::string();
            !ticket.empty())
        {
            tickets.set(grant->session, ticket);
        }
    }

    return tickets;
}
