// +--------------------------------------------------------------------------------------------------+
// | File:        DeskEndpoint.h                                                                      |
// | Description: The local socket the tray app talks to the DeskBroker on, apart from the agent's    |
// |              main one: it exists only while the owner's desktop setting is on, carries nothing   |
// |              else, and on a machine-wide agent serves the user at the screen.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/DeskBroker.h"
#include "updraft/ipc/Server.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// The local socket the tray app talks to the DeskBroker on, apart from the agent's main one: it exists only while the
// owner's desktop setting is on, carries nothing else, and on a machine-wide agent serves the user at the screen.
class UPDRAFT_AGENT_EXPORT DeskEndpoint
{
public:
    DeskEndpoint(io::Reactor& reactor, DeskBroker& broker, Scope scope);
    bool listen(const std::string& agentName, std::string* err);
    void announce(); // tells the tray app to ask again; says nothing about what changed
    // "" = allowed. A per-user agent: its own user. A machine-wide one: the user at the screen (or an administrator).
    static std::string authorize(Scope scope, const ipc::Peer& peer,
                                 const std::function<bool(const ipc::Peer&)>& atScreen);
    // Lets nobody else in, and says no more than that. Strangers are not even kept connected; one tray app needs one
    // connection, and a restarted one briefly two.
    static void onlyAtTheScreen(ipc::Server* server, Scope scope);

private:
    Scope m_scope;
    ipc::Server m_server;
};

} // namespace updraft::agent
