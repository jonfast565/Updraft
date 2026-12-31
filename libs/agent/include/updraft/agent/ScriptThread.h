// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptThread.h                                                                      |
// | Description: The scripts the fleet has this machine run, one at a time, each on a thread of its  |
// |              own.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_run/ScriptResult.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Script.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace updraft::agent
{

// The scripts the fleet has this machine run, one at a time, each on a thread of its own. What is public is for the
// scheduler's thread only; it goes away together with the script.
class UPDRAFT_AGENT_EXPORT ScriptThread
{
public:
    struct Host
    {
        std::function<void(const std::string& command, bool paused)> changed; // its processes are stopped, or go again
        std::function<void(const std::string& command)> ended;                // before its result is told
        std::function<void(const std::string& level, const std::string& text)> record; // always kept
    };

    ScriptThread(const AgentConfig& config, io::Scheduler& scheduler, CommandReports& reports, Host host);
    ~ScriptThread();
    ScriptThread(const ScriptThread&) = delete;
    ScriptThread& operator=(const ScriptThread&) = delete;

    std::string refusal(const fleet::Script& script) const; // scripts-off, interpreter or busy; "" = it may start
    bool start(const fleet::Command& command, const fleet::ApprovedBy& by);

    const std::string& running() const { return m_command; } // the command; "" = none

    bool paused() const { return m_pause; }

    void pause(bool paused) { m_pause = paused; } // at its next look

    void cancel() { m_cancel = true; }

private:
    void changed(const std::string& command, bool paused);
    void ended(const std::string& command, const ScriptResult& result);
    void sealEnd(const std::string& command, const ScriptResult& result);

    const AgentConfig& m_config;
    io::Scheduler& m_scheduler;
    CommandReports& m_reports;
    Host m_host;
    std::thread m_thread; // joined before the next one
    std::atomic<bool> m_cancel{ false };
    std::atomic<bool> m_pause{ false }; // while set, the script's process group is stopped
    std::string m_command;
};

} // namespace updraft::agent
