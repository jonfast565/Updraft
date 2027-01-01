#include "MachineDoor.h"

#include "AbilityStore.h"
#include "HelpStore.h"
#include "Replies.h"
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover/Question.h"

#include <algorithm>

using updraft::base::Json;
using updraft::base::Time;
using updraft::discover::FleetPapers;
using updraft::discover::Question;
using updraft::http::HttpServer;

// Everything a machine sends but its first request is signed with its key: what it may do depends on who it is.
bool MachineDoor::handle(const ResponderPtr& s, const Request& r)
{
    const bool mine =
        r.path == "/v1/report" || r.path == "/v1/live" || r.path == "/v1/renew" || FilesApi::isMachines(r.path);
    if (!mine && r.path != "/v1/enroll" && r.path != FleetPapers::kPath)
    {
        return false;
    }

    if (r.method != "POST" && r.path != "/v1/live")
    {
        s->sendJson(405, Replies::message(false, "use POST"));
        return true;
    }

    if (r.path != "/v1/live" && !FilesApi::isMachines(r.path))
    {
        return Replies::send(s, answer(r));
    }

    const auto who = m_around.enrollments.admit(r, Time::now());

    if (who.machine.empty())
    {
        return Replies::send(s, who.answer);
    }

    if (r.path == "/v1/live")
    {
        m_around.live.serveAgent(s, r, who.machine);
    }
    else
    {
        FilesApi::send(s, m_around.files.tell(r, who.machine));
    }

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

    if (r.path == FleetPapers::kPath)
    {
        const Json asked = body();

        return asked["question"].isString() ? papersFor(asked["question"].asString())
                                            : papers(asked["code"].asString(), now);
    }

    const auto who = m_around.enrollments.admit(r, now);

    if (who.machine.empty())
    {
        return who.answer;
    }

    return r.path == "/v1/renew" ? m_around.enrollments.renew(who.machine, body(), now) : takeReport(r, who.machine);
}

// For a machine that has a code and nothing else. None of it is secret, and it counts for nothing before the code's
// other half, which this server doesn't know, has said which root is meant.
ServerApprover::Answer MachineDoor::papers(const std::string& code, updraft::base::TimePoint now) const
{
    const auto check = m_around.enrollments.vouchedBy(code, now);

    if (!check)
    {
        return { 403, Replies::message(false, "this code has ended, or was never made here") };
    }

    return papersWith(*check);
}

// For a person's program that knows the root, which every machine of the fleet does, and no trust file yet.
ServerApprover::Answer MachineDoor::papersFor(const std::string& question) const
{
    const auto asked = Question::parse(question);

    const auto isMeant = [&asked](const auto& root)
    {
        return asked->what() == Question::For::Fleet && asked->meansFleet(root.key());
    };

    const auto& roots = m_around.trust.roots();

    return asked && std::ranges::any_of(roots, isMeant)
               ? papersWith({})
               : ServerApprover::Answer{ 403, Replies::message(false, "that is another fleet") };
}

ServerApprover::Answer MachineDoor::papersWith(const MachineRegister::Vouched& vouched) const
{
    FleetPapers papers;
    papers.check = vouched.root;
    papers.account = vouched.account;
    papers.serverCheck = vouched.server;

    for (const auto& root : m_around.trust.roots())
    {
        papers.roots.push_back(root.der());
    }

    const Json files = m_around.updates.trustAfter({});

    papers.trust = files["file"].asString();
    papers.signature = files["signature"].asString();
    papers.chain = files["roots"].asString();

    if (papers.roots.empty() || papers.trust.empty())
    {
        return { 404, Replies::message(false, "this server does not know the fleet's root (root, updates)") };
    }

    return { 200, papers.toJson().set("ok", true) };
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
