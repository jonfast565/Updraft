#include "updraft/agent/DeskEndpoint.h"

#include "updraft/agent_sessions/ConsoleUser.h"
#include "updraft/ipc/Client.h"
#if !(defined(_WIN32)) && !(defined(__APPLE__))
#include "updraft/base/Text.h"
#endif

#ifdef _WIN32
#include <windows.h>
#include <wtsapi32.h>
#endif
#if !(defined(_WIN32)) && (defined(__APPLE__))
#include <sys/stat.h>
#endif

namespace updraft::agent
{

DeskEndpoint::DeskEndpoint(io::Reactor& reactor, DeskBroker& broker, Scope scope)
    : m_scope(scope),
      m_server(reactor,
               [&broker](const std::string& m, const base::Json& p)
               {
                   return broker.handle(m, p);
               })
{
    // strangers are not even kept connected; one tray app needs one connection, and a restarted one briefly two
    const auto admission = [this](const ipc::Peer& peer)
    {
        return authorize(m_scope, peer, &ConsoleUser::is);
    };

    m_server.setAdmission(admission, 4, 16);

    const auto authorizer = [this](const std::string&, const ipc::Peer& peer)
    {
        return authorize(m_scope, peer, &ConsoleUser::is);
    };

    m_server.setAuthorizer(authorizer);
}

bool DeskEndpoint::listen(const std::string& agentName, std::string* err)
{
    m_server.setOpenToUsers(m_scope == Scope::System);
    return m_server.listen(ipc::Client::deskName(agentName), m_scope == Scope::System, err);
}

void DeskEndpoint::announce()
{
    m_server.broadcast("deskChanged", base::Json::Object());
}

void DeskEndpoint::onlyAtTheScreen(ipc::Server* server, Scope scope)
{
    const auto who = [scope](const ipc::Peer& peer)
    {
        return authorize(scope, peer, &ConsoleUser::is).empty()
                   ? std::string()
                   : std::string("refused: only the user at this machine's screen");
    };

    server->setAdmission(who, 4, 16);

    auto authorizer = [who](const std::string&, const ipc::Peer& peer)
    {
        return who(peer);
    };

    server->setAuthorizer(std::move(authorizer));
}

std::string DeskEndpoint::authorize(Scope scope, const ipc::Peer& peer,
                                    const std::function<bool(const ipc::Peer&)>& atScreen)
{
    if (!peer.known)
    {
        return "refused: the caller could not be identified";
    }

    if (peer.sameUser)
    {
        return {};
    }

    if (scope == Scope::System && (peer.admin || atScreen(peer)))
    {
        return {};
    }

    return "refused: only the user at this machine's screen may share it";
}

} // namespace updraft::agent
