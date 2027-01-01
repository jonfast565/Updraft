#include "CommandsApi.h"

#include "FleetFields.h"
#include "Replies.h"
#include "updraft/base/Text.h"

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

bool CommandsApi::handle(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto isUnder = [&r](const std::string& path)
    {
        return r.path == path || r.path.starts_with(path + '/');
    };

    if (r.path == "/admin/commands")
    {
        return commands(s, r, by);
    }

    if (isUnder("/admin/pending"))
    {
        return pending(s, r);
    }

    if (isUnder("/admin/automation"))
    {
        return automation(s, r, by);
    }

    return isUnder("/admin/drafts") && drafts(s, r, by);
}

bool CommandsApi::commands(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto now = Time::now();

    if (r.method == "GET")
    {
        Json out = m_around.commands.list(now);

        m_around.automation.mark(&out, by.readsScripts());

        if (RetentionPolicy::limited(m_around.retention.commandsDays))
        {
            out.set("kept_days", *m_around.retention.commandsDays);
        }

        s->sendJson(200, out.set("ok", true));
        return true;
    }

    if (r.method != "POST")
    {
        s->sendJson(405, Replies::message(false, "use GET or POST"));
        return true;
    }

    std::string id;

    const std::string why = push(r.body, { by.account.id, by.session.id }, now, &id);
    if (!why.empty())
    {
        m_around.audit.commandRefused(why, now);
        s->sendJson(400, Replies::message(false, why));
        return true;
    }

    s->sendJson(200, Json().set("id", id).set("ok", true));
    return true;
}

std::string CommandsApi::push(const std::string& envelope, const DeskRelay::Holder& holder,
                              updraft::base::TimePoint now, std::string* id)
{
    std::string why;

    // The relay must have room before a machine can be told to come to it, and gives a place only to a queued command.
    // Requests are handled one at a time, so nothing comes between.
    const auto queue = CommandQueue::open(envelope, &why);

    if (queue && m_around.trust.now().file())
    {
        why = m_around.trust.approversOf(*updraft::fleet::CommandEnvelope::parse(envelope), now)
                  .error; // no machine would take it
    }

    if (queue && why.empty())
    {
        why = m_around.desk.refusal(*queue, now);
    }

    if (queue && why.empty())
    {
        why = m_around.files.claim(*queue, now);
    }

    if (why.empty())
    {
        why = m_around.commands.enqueue(envelope, now, id);
    }

    if (!why.empty())
    {
        return why;
    }

    m_around.desk.admit(*queue, holder);
    m_around.audit.commandPushed(envelope, now);
    m_around.live.changed({ "commands", "command:" + *id });
    m_around.live.queued(*queue);
    return {};
}

void CommandsApi::wake(std::string_view envelope)
{
    std::string why;
    if (const auto queue = CommandQueue::open(envelope, &why))
    {
        m_around.live.queued(*queue);
    }
}

// /admin/pending, /admin/pending/<id>/cosign and /admin/pending/<id>/decline
bool CommandsApi::pending(const ResponderPtr& s, const Request& r)
{
    const std::vector<std::string> parts =
        updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const bool one = parts.size() == 3 && (parts[2] == "cosign" || parts[2] == "decline");

    if (parts.size() != 1 && !one)
    {
        return false;
    }

    const auto now = Time::now();

    if (!one && r.method == "GET")
    {
        Json out = m_around.pending.list(now);

        s->sendJson(200, out.set("ok", true));
        return true;
    }

    if (r.method != "POST")
    {
        s->sendJson(405, Replies::message(false, one ? "use POST" : "use GET or POST"));
        return true;
    }

    if (one && parts[2] == "decline")
    {
        const std::string denied = m_around.pending.envelope(parts[1]);
        const bool gone = m_around.pending.deny(parts[1]);

        if (gone)
        {
            m_around.audit.command("command-declined", denied, {}, now);
        }

        m_around.live.changed({ "pending", "commands" });
        s->sendJson(gone ? 200 : 404, Replies::message(gone, gone ? "declined" : "no such command is waiting"));
        return true;
    }

    const auto body = HttpServer::parseObject(r.body);
    std::string id = one ? parts[1] : std::string();
    const std::string waiting = one ? m_around.pending.envelope(id) : std::string();

    const std::string why = !body ? "expected a JSON object"
                            : one ? m_around.pending.approve(id, *body, now)
                                  : wait(*body, now, &id);
    if (!why.empty())
    {
        m_around.audit.commandRefused(why, now);
        s->sendJson(400, Replies::message(false, why));
        return true;
    }

    m_around.audit.command(one ? "command-cosigned" : "command-waiting", one ? waiting : m_around.pending.envelope(id),
                           one ? (*body)["key"].asString() : std::string(), now);
    s->sendJson(200, Json().set("id", id).set("ok", true));
    m_around.live.changed({ "pending", "commands", "command:" + id });

    if (one)
    {
        wake(waiting);
    }

    return true;
}

std::string CommandsApi::wait(const Json& body, updraft::base::TimePoint now, std::string* id)
{
    std::string why;

    const auto command = CommandQueue::open(body["envelope"].dump(), &why);
    if (command && (why = m_around.files.claim(*command, now)).empty())
    {
        why = m_around.pending.add(body, now, id);
    }

    return why;
}

// /admin/drafts, /admin/drafts/<id> and /admin/drafts/<id>/decline or /sent
bool CommandsApi::drafts(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto parts = updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const std::string id = parts.size() > 1 ? parts[1] : std::string();
    const std::string verb = parts.size() == 3 ? parts[2] : std::string();
    const auto now = Time::now();

    if (r.method == "GET")
    {
        const auto out = id.empty() ? std::optional<Json>(m_around.drafts.list(now)) : m_around.drafts.state(id, now);

        s->sendJson(out ? 200 : 404, out ? Json(*out).set("ok", true) : Replies::message(false, "no such draft"));
        return true;
    }

    const Json body = HttpServer::parseObject(r.body).value_or(Json());
    if (id.empty())
    {
        std::string made;

        const std::string why = m_around.drafts.add(body, by.label(), now, &made);
        if (!why.empty())
        {
            s->sendJson(400, Replies::message(false, why));
            return true;
        }

        m_around.audit.changed("draft-made", made, Json().set("action", body["command"]["action"].asString()), now);
        s->sendJson(200, Json().set("id", made).set("ok", true));
    }
    else
    {
        const std::string command = body["command"].asString();
        const bool sent = verb == "sent";

        if (sent && !m_around.commands.envelope(command) && m_around.pending.envelope(command).empty())
        {
            s->sendJson(400, Replies::message(false, "the server has no such command"));
            return true;
        }

        if (!(sent ? m_around.drafts.sent(id, command, now) : m_around.drafts.deny(id, now)))
        {
            s->sendJson(404, Replies::message(false, "that draft doesn't wait any more"));
            return true;
        }

        m_around.audit.changed(sent ? "draft-sent" : "draft-declined", id,
                               sent ? Json().set("command", command) : Json(Json::Object{}), now);
        s->sendJson(200, Replies::message(true, sent ? "sent" : "declined"));
    }

    m_around.live.changed({ "drafts" });
    return true;
}

// Commands that no person signs (AutomationApprover.h). Who may ask was decided at the door.
bool CommandsApi::automation(const ResponderPtr& s, const Request& r, const Caller& by)
{
    const auto parts = updraft::base::Text::split(r.path.substr(std::string("/admin/").size()), '/');
    const std::string verb = parts.size() > 1 ? parts[1] : std::string();
    const auto now = Time::now();

    if (r.method == "GET" && verb.empty())
    {
        s->sendJson(200, Json().set("automation", m_around.automation.state(now)).set("ok", true));
        return true;
    }

    if (r.method == "GET")
    {
        const std::string machine = r.query.value("machine");
        std::int64_t after = 0;

        if (!FleetFields::machineId(machine))
        {
            s->sendJson(400, Replies::message(false, "machine must be a machine id"));
            return true;
        }

        if (!r.query.value("after").empty() &&
            (!updraft::base::Text::toInt64(r.query.value("after"), &after) || after < 0))
        {
            s->sendJson(400, Replies::message(false, "after must be a number"));
            return true;
        }

        auto out = m_around.automation.output(parts[2], machine, after);

        if (!out)
        {
            s->sendJson(404, Replies::message(false, "automation approved no such command"));
            return true;
        }

        m_around.audit.read("output-read", parts[2], machine, now);
        m_around.removed.annotateOutput(parts[2], machine, &*out);
        s->sendJson(200, out->set("ok", true));
        return true;
    }

    const Json body = HttpServer::parseObject(r.body).value_or(Json());
    const auto a = verb == "run"      ? m_around.automation.run(body, by.label(), now)
                   : verb == "stop"   ? m_around.automation.stop(by.label(), now)
                   : verb == "resume" ? m_around.automation.resume(now)
                                      : m_around.automation.replace(body["replace"].asString(), now);

    s->sendJson(a.status, a.body);
    m_around.live.changed({ "automation", "commands" });
    return true;
}
