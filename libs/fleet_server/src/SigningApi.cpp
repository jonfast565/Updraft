#include "SigningApi.h"

#include "Replies.h"
#include "updraft/base/Text.h"

using updraft::base::Json;
using updraft::base::Time;
using updraft::http::HttpServer;

bool SigningApi::handle(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    return approver(s, r, caller) || settings(s, r, caller) || repository(s, r, caller);
}

// What the server signs, and who may (ServerApprover.h, TrustDesk.h). Who may ask was decided at the door.
bool SigningApi::approver(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    static const std::string one = "/admin/requests/";
    const auto body = r.method == "POST" ? HttpServer::parseObject(r.body).value_or(Json()) : Json();
    const auto now = Time::now();
    std::optional<ServerApprover::Answer> answer;

    if (r.path == "/admin/signer")
    {
        answer = r.method == "GET"
                     ? ServerApprover::Answer{ 200, Json().set("signer", m_around.approver.state(now)).set("ok", true) }
                     : m_around.approver.replace(body["replace"].asString(), now);
    }
    else if (r.path == "/admin/policy")
    {
        answer = m_around.approver.changePolicy(body, caller.label(), now);
    }
    else if (r.path == "/admin/catalog")
    {
        const std::string missing = m_around.repository.missingIcon(body["changes"]);

        answer = missing.empty() ? m_around.approver.changeCatalog(body, caller.label(), now)
                                 : ServerApprover::Answer{ 400, Replies::message(false, missing) };

        if (answer->status == 200)
        {
            m_around.live.changed({ "software" });
        }
    }
    else if (r.path == "/admin/requests")
    {
        answer = r.method == "GET" ? m_around.trustDesk.round() : m_around.trustDesk.ask(body, caller.label(), now);
    }
    else if (r.path.starts_with(one))
    {
        answer = m_around.trustDesk.withdraw(r.path.substr(one.size()), now);
    }
    else if (r.path == "/admin/trust" && r.method == "POST")
    {
        answer = m_around.trustDesk.publish(body, now);
    }

    if (answer && r.method != "GET" && answer->status == 200)
    {
        tellOfUpdates();
    }

    return Replies::send(s, answer);
}

void SigningApi::tellOfUpdates()
{
    if (!m_around.news.look())
    {
        return;
    }

    m_around.live.updatesChanged();

    if (m_around.follower)
    {
        m_around.follower->look();
    }
}

// Releases and icons (Repository.h), and where releases are fetched from (ReleaseFollower.h).
bool SigningApi::repository(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    const auto now = Time::now();
    auto handle = std::optional<Repository::Answer>();

    if (r.path == "/admin/releases/check" || r.path == "/admin/releases/source")
    {
        handle = m_around.follower
                     ? m_around.follower->handle(r.method, r.path, HttpServer::parseObject(r.body).value_or(Json()),
                                                 caller.label(), now)
                     : Repository::Answer
                     {
                         409, Replies::message(false, "This server hands out no updates, or has no "
                                                      "root certificate (--updates, --root).")
                     };
    }

    if (!handle)
    {
        handle = m_around.repository.handle(r.method, r.path, r.query.value("at"), r.body, now);
    }

    if (handle && m_around.follower && handle->status == 200 && r.path == "/admin/releases")
    {
        handle->body.set("followed", m_around.follower->state(now));
    }

    if (const auto parts = updraft::base::Text::split(r.path, '/'); handle && m_around.follower &&
                                                                    handle->status == 200 && r.method == "DELETE" &&
                                                                    parts.size() == 5 && parts[2] == "releases")
    {
        m_around.follower->removed(parts[3], parts[4]);
    }

    return Replies::send(s, handle);
}

// What the machines are set to (SettingsDesk.h).
bool SigningApi::settings(const ResponderPtr& s, const Request& r, const Caller& caller)
{
    static const std::string all = "/admin/machine-settings";
    static const std::string one = all + "/machines/";

    if (r.path != all && !r.path.starts_with(all + '/'))
    {
        return false;
    }

    const auto body = r.method == "GET" ? Json() : HttpServer::parseObject(r.body).value_or(Json());
    const auto now = Time::now();

    ServerApprover::Answer answer
    {
        404,
        Replies::message(false, "not found")
    };

    if (r.path == all)
    {
        answer = r.method == "GET" ? m_around.settings.list(now) : m_around.settings.change(body, caller.label(), now);
    }
    else if (r.path == all + "/states")
    {
        answer = m_around.settings.states();
    }
    else if (r.path == all + "/waiting")
    {
        answer = m_around.settings.waiting(now);
    }
    else if (r.path == all + "/signed")
    {
        answer = m_around.settings.takeApproved(body, caller.label(), now);
    }
    else if (r.path.starts_with(one))
    {
        answer = m_around.settings.machine(r.path.substr(one.size()));
    }

    if (r.method != "GET" && answer.status == 200)
    {
        m_around.live.settingsChanged();
    }

    return Replies::send(s, answer);
}
