#include "updraft/agent/RestartEndpoint.h"

#include "updraft/agent/ConsoleUser.h"
#include "updraft/agent/DeskEndpoint.h"
#include "updraft/agent/RestartKeeper.h"
#include "updraft/ipc/Client.h"

namespace updraft::agent
{

using base::Json;
using ipc::Reply;

RestartEndpoint::RestartEndpoint(io::Reactor& reactor, RestartKeeper& keeper, std::function<base::TimePoint()> now,
                                 Scope scope)
    : m_scope(scope),
      m_keeper(keeper),
      m_server(reactor,
               [this, now = std::move(now)](const std::string& m, const Json& p)
               {
                   return handle(m_keeper, now(), m, p);
               })
{
    const auto who = [this](const ipc::Peer& peer)
    {
        return DeskEndpoint::authorize(m_scope, peer, &ConsoleUser::is).empty()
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

bool RestartEndpoint::listen(const std::string& agentName, std::string* err)
{
    m_server.setOpenToUsers(m_scope == Scope::System);
    return m_server.listen(ipc::Client::restartName(agentName), m_scope == Scope::System, err);
}

void RestartEndpoint::announce()
{
    m_server.broadcast("restartChanged", Json().set("restart", m_keeper.view()));
}

Reply RestartEndpoint::handle(RestartKeeper& keeper, base::TimePoint now, const std::string& method, const Json& params)
{
    if (method == "restartStatus")
    {
        return Reply::ok(Json().set("restart", keeper.view()));
    }

    if (method != "postponeRestart")
    {
        return Reply::fail("unknown method '" + method + "'");
    }

    const auto minutes = params["minutes"].integer();

    if (!minutes || *minutes < 1 || *minutes > AgentConfig::Restart::kMaxDeferHours * 60)
    {
        return Reply::fail("minutes must be 1 to 10080");
    }

    const std::string why = keeper.postpone(now + std::chrono::minutes(*minutes));

    return why.empty() ? Reply::ok(Json().set("restart", keeper.view())) : Reply::fail(why);
}

} // namespace updraft::agent
