#include "updraft/agent/PortalEndpoint.h"

#include "updraft/agent/AgentEngine.h"
#include "updraft/agent/ConsoleUser.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/ipc/Client.h"

#include <map>
#include <set>

namespace updraft::agent
{

using base::Json;
using ipc::Reply;

PortalEndpoint::PortalEndpoint(io::Reactor& reactor, AgentEngine& engine)
    : m_engine(engine),
      m_server(reactor,
               [this](const std::string& m, const Json& p, const ipc::Peer& peer)
               {
                   return handle(m_engine, m, p, peer);
               })
{
    const auto who = [this](const ipc::Peer& peer)
    {
        return DeskEndpoint::authorize(m_engine.config().scope, peer, &ConsoleUser::is).empty()
                   ? std::string()
                   : std::string("refused: only the user at this machine's screen");
    };

    m_server.setAdmission(who, 4, 16);

    auto authorizer = [who](const std::string&, const ipc::Peer& peer)
    {
        return who(peer);
    };

    m_server.setAuthorizer(std::move(authorizer));
}

bool PortalEndpoint::listen(const std::string& agentName, std::string* err)
{
    const bool system = m_engine.config().scope == Scope::System;

    m_server.setOpenToUsers(system);
    return m_server.listen(ipc::Client::portalName(agentName), system, err);
}

void PortalEndpoint::engineEvent(const std::string& name, const Json& params)
{
    static const std::set<std::string, std::less<>> changes
    {
        "softwareChanged", "stateChanged", "policyUpdated", "jobFinished"
    };

    if (changes.contains(name))
    {
        m_server.broadcast("portalChanged", Json::Object{});
    }

    if (name == "healthChanged" || name == "servicesChanged" || name == "helpChanged" || name == "rightsChanged")
    {
        return m_server.broadcast(name, Json::Object{});
    }

    if (name == "checkStarted" || name == "checkFinished")
    {
        return m_server.broadcast("portalChecking", Json().set("on", name == "checkStarted"));
    }

    if (name == "softwareIcon")
    {
        m_server.broadcast("portalIcon", params);
    }

    if (name != "jobProgress")
    {
        return;
    }

    m_server.broadcast("portalProgress", Json()
                                             .set("id", params["product"])
                                             .set("phase", params["phase"])
                                             .set("progress", params["progress"])
                                             .set("remaining", params["remaining"]));
}

Reply PortalEndpoint::handle(AgentEngine& e, const std::string& method, const Json& p, const ipc::Peer& peer)
{
    if (auto own = e.selfService() ? e.selfService()->handle(method, p, peer) : std::nullopt)
    {
        return *own;
    }

    const bool open = e.config().portal.enabled; // the socket may be there for self-service alone

    if (!open && method == "portal")
    {
        return Reply::ok(Json().set("enabled", false).set("serial", -1).set("total", 0).set("packages", Json::Array{}));
    }

    if (!open && method != "checkNow")
    {
        return Reply::fail("off");
    }

    const std::string id = p["id"].asString();

    const auto done = [](const std::string& why)
    {
        return why.empty() ? Reply::ok() : Reply::fail(why);
    };

    if (method == "portal")
    {
        return Reply::ok(e.portal(std::size_t(std::max<std::int64_t>(0, p["offset"].integer().value_or(0)))));
    }

    if (method == "checkNow")
    {
        return e.checkNow(), Reply::ok();
    }

    if (method == "portalIcon")
    {
        const Json icon = e.portalIcon(p["icon"].asString());

        return icon.size() > 0 ? Reply::ok(icon) : Reply::fail("not-offered");
    }

    if (!Grant::validId(id))
    {
        return Reply::fail(method.starts_with("portal") ? "not-offered" : "unknown method '" + method + "'");
    }

    if (method == "portalInstall")
    {
        return done(e.portalInstall(id));
    }

    if (method == "portalRemove")
    {
        return done(e.portalRemove(id));
    }

    if (method == "portalRequest")
    {
        return done(e.portalRequest(id, p["note"].asString()));
    }

    if (method != "portalPackage")
    {
        return Reply::fail("unknown method '" + method + "'");
    }

    const Json one = e.portalPackage(id);

    return one.size() > 0 ? Reply::ok(one) : Reply::fail("not-offered");
}

} // namespace updraft::agent
