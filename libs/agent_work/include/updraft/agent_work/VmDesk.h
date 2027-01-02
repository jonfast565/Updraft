// +--------------------------------------------------------------------------------------------------+
// | File:        VmDesk.h                                                                            |
// | Description: The virtual machines of this computer, for the fleet's commands: the runner that    |
// |              does the work, while the owner's vms setting is on, and what it needs of the boot   |
// |              server.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_work/Export.h"
#include "updraft/agent_work/PoolKeeper.h"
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

struct AgentConfig;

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

    const PoolKeeper* pools() const { return m_pools.get(); } // null without build pools

private:
    std::map<std::string, std::string> loaders() const;
    void beginPools();
    std::map<std::string, bool> pausedPools() const; // as a person left them
    static bool isForPool(const fleet::VmEntry& e);
    std::string poolRefusal(const fleet::Vms& vms) const;
    void pausePools(const fleet::Command& command);

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    CommandReports& m_reports;
    Host m_host;
    std::unique_ptr<VmRunner> m_runner;
    std::unique_ptr<PoolKeeper> m_pools;
};

} // namespace updraft::agent
