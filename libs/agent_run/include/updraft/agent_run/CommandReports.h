// +--------------------------------------------------------------------------------------------------+
// | File:        CommandReports.h                                                                    |
// | Description: What this machine tells the fleet about the commands it carries out: their output,  |
// |              piece by piece, and how each one ended.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_run/ScriptSecrecy.h"
#include "updraft/base/Json.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// What this machine tells the fleet about the commands it carries out: their output, piece by piece, and how each one
// ended. The output of an encrypted script is sealed here. For the engine's thread only.
class UPDRAFT_AGENT_RUN_EXPORT CommandReports
{
public:
    struct Host
    {
        std::function<std::string()> machine;                                          // as reports call it
        std::function<void(const base::Json&)> queue;                                  // into the outbox
        std::function<void(const std::string& level, const std::string& text)> record; // always kept
        std::function<void(const std::string& level, const std::string& text)> log;
    };

    CommandReports(const MachineIdentity& identity, Host host);

    // Each piece is its own record and goes out at once, so the console sees the output while the work runs.
    void output(const std::string& command, const ScriptChunk& chunk);
    // The final result, with whatever else belongs to it
    void ended(const std::string& command, const std::string& outcome, const std::string& code,
               const base::Json& more = {});
    // The same with a line in the activity log. `kind` says there what it was: "vm", "fetch"
    void endedAs(const std::string& kind, const std::string& command, const std::string& outcome,
                 const std::string& code, const std::string& detail);

    ScriptSecrecy& secrecy() { return m_secrecy; }

private:
    Host m_host;
    ScriptSecrecy m_secrecy;
};

} // namespace updraft::agent
