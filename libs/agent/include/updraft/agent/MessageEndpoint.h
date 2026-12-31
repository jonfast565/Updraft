// +--------------------------------------------------------------------------------------------------+
// | File:        MessageEndpoint.h                                                                   |
// | Description: The local socket the tray app gets messages for the person at the screen from, and  |
// |              says on that it has shown them.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/ipc/Server.h"

#include <string>

namespace updraft::agent
{

class MessageKeeper;

// The local socket the tray app gets messages for the person at the screen from, and says on that it has shown them.
// Like the restart's (RestartEndpoint) it is apart from the agent's main one, which a machine-wide agent closes to
// ordinary users.
class UPDRAFT_AGENT_EXPORT MessageEndpoint
{
public:
    MessageEndpoint(io::Reactor& reactor, MessageKeeper& keeper, Scope scope);
    bool listen(const std::string& agentName, std::string* err);
    void announce();

    void setPeerLookup(ipc::Server::PeerLookup f) { m_server.setPeerLookup(std::move(f)); } // tests

    // messages, and messageShown {"id"}
    static ipc::Reply handle(MessageKeeper& keeper, const std::string& method, const base::Json& params);

private:
    Scope m_scope;
    MessageKeeper& m_keeper;
    ipc::Server m_server;
};

} // namespace updraft::agent
