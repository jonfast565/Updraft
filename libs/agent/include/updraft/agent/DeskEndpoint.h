#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/DeskBroker.h"
#include "updraft/agent/Export.h"
#include "updraft/ipc/Server.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// The user at this machine's own screen, from the operating system.
class UPDRAFT_AGENT_EXPORT ConsoleUser
{
public:
    static bool is(const ipc::Peer& peer); // false when it cannot be told
    static bool nobody();                  // nobody is logged in there, for sure
};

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

private:
    Scope m_scope;
    ipc::Server m_server;
};

} // namespace updraft::agent
