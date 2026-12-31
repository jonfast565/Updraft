// +--------------------------------------------------------------------------------------------------+
// | File:        SessionHelper.h                                                                     |
// | Description: The program that shows this machine's screen for one session without anybody there  |
// |              (libs/desk_helper), started by a machine-wide agent whose owner allows that         |
// |              (`desktop.unattended`).                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_sessions/Export.h"

#include <string>

namespace updraft::agent
{

// The program that shows this machine's screen for one session without anybody there (libs/desk_helper), started by a
// machine-wide agent whose owner allows that (`desktop.unattended`). It has the system's rights, because only those
// reach the sign-in screen, the lock screen and the system's prompts. What it needs beyond them from the agent is here
// as well.
class UPDRAFT_AGENT_SESSIONS_EXPORT SessionHelper
{
public:
    // "" when it was started; it says hello by itself then, with `pass`. Else why not.
    static std::string start(const std::string& ipcName, const std::string& pass);
    static std::string pressAttention(); // Windows: Ctrl+Alt+Del. "" or why not
    static void lockScreen();
    // A Mac starts it at the sign-in screen itself, from a file that has to be there before: written when `on`, else
    // taken away.
    static std::string prepare(const std::string& ipcName, bool on);
    static std::string program(const std::string& agentDir); // "" when it isn't there
    static std::string passFile(const std::string& ipcName); // on a Mac
};

} // namespace updraft::agent
