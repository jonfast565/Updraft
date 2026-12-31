// +--------------------------------------------------------------------------------------------------+
// | File:        VmDesk.h                                                                            |
// | Description: The virtual machines of this computer, for the fleet's commands: the runner that    |
// |              does the work, while the owner's vms setting is on, and what it needs of the boot   |
// |              server.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/VmRunner.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Vms.h"
#include "updraft/io/Scheduler.h"

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

// The virtual machines of this computer, for the fleet's commands: the runner that does the work, while the owner's
// vms setting is on, and what it needs of the boot server.
class UPDRAFT_AGENT_WORK_EXPORT VmDesk
{
public:
    struct Host
    {
        std::function<void()> changed; // the list of VMs the console has is out of date
        std::function<void(const std::string& level, const std::string& text)> record; // always kept
    };

    VmDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, CommandReports& reports, Host host);

    void begin();                                     // and goes on with what the agent was doing when it stopped
    std::string refusal(const fleet::Vms& vms) const; // vms-off or the runner's reason; "" = it may start
    bool start(const fleet::Command& command);
    void bootChanged(); // the boot server's network is known now

    VmRunner* runner() const { return m_runner.get(); } // null while vms are off

private:
    std::map<std::string, std::string> loaders() const;

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    CommandReports& m_reports;
    Host m_host;
    std::unique_ptr<VmRunner> m_runner;
};

} // namespace updraft::agent
