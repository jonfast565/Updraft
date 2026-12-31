// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootDesk.h                                                                       |
// | Description: The boot server role of this computer, for the fleet's commands.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/CommandReports.h"
#include "updraft/agent_work/BootServer.h"
#include "updraft/agent_work/Export.h"
#include "updraft/base/Json.h"
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Netboot.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Scheduler.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

// The boot server role of this computer, for the fleet's commands. The server runs while the owner has it on, and the
// plan it was serving is kept in the state database.
class UPDRAFT_AGENT_WORK_EXPORT NetbootDesk
{
public:
    struct Host
    {
        std::function<void(const boot_net::BootNetwork&)> network;                     // which network it serves
        std::function<void(const std::string& level, const std::string& text)> record; // always kept
        std::function<void(const std::string& level, const std::string& text)> log;
    };

    NetbootDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, io::Reactor* reactor,
                CommandReports& reports, Host host);

    void begin();
    std::string refusal(const fleet::Netboot& netboot) const; // netboot-off or the server's reason; "" = it may start
    bool start(const fleet::Command& command);

    const BootServer* server() const { return m_server.get(); } // null while it is off

private:
    BootServer::Host serverHost();
    void drop(const base::Json& saved, const std::string& outcome, const std::string& code);

    const AgentConfig& m_config;
    StateDb& m_db;
    io::Scheduler& m_scheduler;
    io::Reactor* m_reactor;
    CommandReports& m_reports;
    Host m_host;
    std::unique_ptr<BootServer> m_server;
};

} // namespace updraft::agent
