// +--------------------------------------------------------------------------------------------------+
// | File:        SessionApp.h                                                                        |
// | Description: The Updraft app, opened by the agent for whoever is logged in at the screen: a      |
// |              service sees no screen itself, so the app shows it and asks the person.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_sessions/Export.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// The Updraft app, opened by the agent for whoever is logged in at the screen: a service sees no screen itself, so the
// app shows it and asks the person. It runs as that person, with nothing of the agent's rights.
class UPDRAFT_AGENT_SESSIONS_EXPORT SessionApp
{
public:
    // "" when it was started; it says hello by itself then. Else why not. `ipcName`: the agent's, for an app that would
    // not find it.
    static std::string start(Scope scope, const std::string& ipcName);
    // Beside the agent, where the installers put it; "" when it isn't there.
    static std::string program(const std::string& agentDir);
    // `program` as the person at the screen, in their session. On a Mac an app's folder, opened as they would.
    static std::string startFor(const std::string& program, const std::vector<std::string>& args);
};

} // namespace updraft::agent
