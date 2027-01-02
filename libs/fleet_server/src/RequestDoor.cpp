#include "RequestDoor.h"

#include "Replies.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/AuditQuery.h"

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

void RequestDoor::take(const ResponderPtr& s, const Request& r)
{
    if (r.path == "/health")
    {
        Json json;

        s->sendJson(200, json.set("ok", true));
        return;
    }

    if (m_around.desk.serve(s, r) || m_around.updates.serve(s, r))
    {
        return;
    }

    if (r.path == "/metrics" && m_around.metrics && m_around.metrics->allowed(r))
    {
        return m_around.metrics->serve(s, r); // takes the lock only to count
    }

    std::lock_guard lock(m_around.lock);

    if (r.path.starts_with("/v1/") && m_around.machineDoor->handle(s, r))
    {
        return;
    }

    if (r.path == "/metrics" && m_around.metrics)
    {
        m_around.stores.audit->requestRefused(AuditLog::Refusal::Token, r.path, "wrong or missing metrics token",
                                              Time::now());
        return s->sendJson(401, Replies::message(false, "metrics token required"));
    }

    if (r.path == McpDoor::kPath && m_around.mcp)
    {
        return m_around.mcp->serve(s, r);
    }

    if (m_around.oauth && m_around.oauth->serve(s, r))
    {
        if (r.method == "POST")
        {
            m_around.live->changed({ "record" });
        }

        return;
    }

    if (r.path.rfind("/admin/", 0) != 0)
    {
        return s->sendJson(404, Replies::message(false, "not found"));
    }

    takeFrom(s, r, m_around.accounts->whoIs(r));
}

// One request of somebody who said who they are, from the console's door or a program's (McpDoor). Nothing under
// /admin/ is reached another way.
void RequestDoor::takeFrom(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    m_around.stores.audit->setActor(caller.kind == Caller::Kind::Nobody ? std::string() : caller.label());

    const bool goesOn = m_around.accounts->admit(s, r, caller);

    if (goesOn)
    {
        handleAdmitted(s, r, caller);
    }

    m_around.stores.audit->setActor({});

    const bool part = r.method == "PUT" && (r.path.starts_with("/admin/uploads/") ||
                                            r.path.starts_with("/admin/files/")); // one of thousands
    if (r.method != "GET" && !part && r.path != "/admin/live")
    {
        m_around.live->changed({ "record" });
    }

    if (goesOn || r.method == "GET")
    {
        return;
    }

    recheckDesktops(); // a session ended, or an account changed
    m_around.live->recheck();
}

// A key that runs commands reads what came of automation's own (KeyScopes::goesWithRun). What people approved takes the
// scope for private things, as for every key.
bool RequestDoor::ofOthers(const Request& r, const Caller& caller) const
{
    if (caller.kind != Caller::Kind::Program || caller.readsScripts() || r.method != "GET")
    {
        return false;
    }

    const auto parts = updraft::base::Text::split(r.path, '/'); // "", "admin", "files", command, ...
    const bool files = parts.size() > 3 && parts[2] == "files";
    const bool envelope = parts.size() == 5 && parts[2] == "commands" && parts[4] == "envelope";

    return (files || envelope) && !m_around.stores.commands->automatic(parts[3]);
}

void RequestDoor::handleAdmitted(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    if (ofOthers(r, caller))
    {
        return s->sendJson(403,
                           Replies::message(false, "A person approved that: this access key was not made for it."));
    }

    if (r.path == "/admin/live")
    {
        return m_around.live->serveConsole(s, r, caller.account.id, caller.session.id);
    }

    if (r.path == "/admin/audit")
    {
        return handleAudit(s, r);
    }

    if (r.path == "/admin/desk/ticket")
    {
        return handleDeskTicket(s, r, caller);
    }

    if (m_around.machinesApi->handle(s, r, caller) || m_around.alerts->handle(s, r, caller.label()) ||
        m_around.help->handle(s, r, caller.label()) || m_around.signingApi->handle(s, r, caller) ||
        m_around.commandsApi->handle(s, r, caller) || m_around.filesApi->handle(s, r, caller) ||
        m_around.resultsApi->handle(s, r))
    {
        return;
    }

    if (r.path == "/admin/trust" && r.method == "GET")
    {
        // for the consoles, which check it against the root they were given
        const Json trust = m_around.updates.trustAfter(r.query.value("seen"));

        return s->sendJson(200, trust.isNull() ? Json(Json::Object{}) : Json().set("trust", trust));
    }

    if (r.path == "/admin/desk")
    {
        return handleDesk(s, r);
    }

    s->sendJson(404, Replies::message(false, "not found"));
}

// POST /admin/desk/ticket {"session"} -> {"ticket"}: only to the one whose command asked for that session.
void RequestDoor::handleDeskTicket(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    const auto body = HttpServer::parseObject(r.body);
    const std::string ticket =
        body ? m_around.desk.ticket((*body)["session"].asString(), { caller.account.id, caller.session.id })
             : std::string();

    if (ticket.empty())
    {
        return s->sendJson(404, Replies::message(false, "you have no such desktop session"));
    }

    s->sendJson(200, Json().set("ticket", ticket).set("ok", true), { { "Cache-Control", "no-store" } });
}

// GET /admin/audit?after=N&limit=M
void RequestDoor::handleAudit(const ResponderPtr& s, const Request& r)
{
    if (r.method != "GET")
    {
        return s->sendJson(405, Replies::message(false, "use GET"));
    }

    std::string why;
    const auto query = updraft::fleet::AuditQuery::parse(r.query.value("after"), r.query.value("limit"), &why);

    if (!query)
    {
        return s->sendJson(400, Replies::message(false, why));
    }

    auto page = m_around.stores.audit->page(*query);

    if (!page)
    {
        return s->sendJson(500, Replies::message(false, "the server could not read its record"));
    }

    page->keptDays = m_around.retention.auditDays.value_or(0);

    Json out = page->toJson();

    s->sendJson(200, out.set("ok", true));
}

void RequestDoor::handleDesk(const ResponderPtr& s, const Request& r)
{
    if (!Replies::isGet(s, r))
    {
        return;
    }

    Json out = m_around.desk.describe(m_around.port());

    s->sendJson(200, out.set("ok", true));
}

// A screen-sharing session ends when whoever asked for it may no longer: signed out, disabled, demoted.
void RequestDoor::recheckDesktops()
{
    if (m_around.stopping || !m_around.accounts)
    {
        return;
    }

    const auto stillAllowed = [this](const DeskRelay::Holder& h)
    {
        return m_around.accounts->stillAllowed(updraft::accounts::Role::Operator, h.account, h.session);
    };

    m_around.desk.recheck(stillAllowed);
}

void RequestDoor::noteRefused(const Request& request, const std::string& why)
{
    m_around.stores.audit->requestRefused(AuditLog::Refusal::Admin, request.path, why, Time::now());
}
