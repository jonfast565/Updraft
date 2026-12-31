#include "updraft/agent_work/NetbootDesk.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_work/NetbootPlan.h"
#include "updraft/state/StateDb.h"

#include <cstddef>
#include <utility>

namespace updraft::agent
{

NetbootDesk::NetbootDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, io::Reactor* reactor,
                         CommandReports& reports, Host host)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_reactor(reactor),
      m_reports(reports),
      m_host(std::move(host))
{}

std::string NetbootDesk::refusal(const fleet::Netboot& netboot) const
{
    if (!m_config.netboot.enabled)
    {
        return "netboot-off";
    }

    if (!m_server)
    {
        return "start";
    }

    return m_server->refusal(netboot);
}

bool NetbootDesk::start(const fleet::Command& command)
{
    if (!refusal(command.netboot).empty())
    {
        return false;
    }

    m_host.record("info", "command " + command.id + ": " + std::to_string(command.netboot.profiles.size()) +
                              " boot profile(s)");
    m_server->setPlan(command.id, command.expires, command.netboot);
    return true;
}

BootServer::Host NetbootDesk::serverHost()
{
    BootServer::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_reports.output(id, c);
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        m_reports.endedAs("netboot", id, outcome, code, detail);
    };

    host.save = [this](const std::string& plan)
    {
        m_db.setSetting("netboot.plan", plan);
    };

    host.log = m_host.log;

    host.network = m_host.network;

    return host;
}

// The boot server runs while the owner has it on, with or without a command; a plan it was serving when the agent
// stopped is picked up again (its files are checked again first).
void NetbootDesk::begin()
{
    const auto saved = base::Json::parse(m_db.setting("netboot.plan"));
    const bool hasPlan = saved && saved->isObject();

    if (!m_config.netboot.enabled)
    {
        // the owner has since turned it off: the command it was serving ends here
        if (hasPlan)
        {
            drop(*saved, "refused", "netboot-off");
        }

        return;
    }

    BootServer::Options options;
    options.scope = m_config.scope;
    options.downloadsDir = m_config.downloads.dir;
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    options.reactor = m_reactor;

    m_server = std::make_unique<BootServer>(m_scheduler, m_config.netboot, options, serverHost());
    m_server->start(); // a problem is logged; most are tried again every minute, and a saved plan waits for that

    if (!hasPlan)
    {
        return;
    }

    if (auto plan = NetbootPlan::fromJson(*saved))
    {
        return m_server->resume(std::move(*plan));
    }

    drop(*saved, "failed", "state");
}

// A saved plan that will not be served: its command gets a final result (never left at "started"), and it is dropped.
void NetbootDesk::drop(const base::Json& saved, const std::string& outcome, const std::string& code)
{
    m_db.setSetting("netboot.plan", {});

    const std::string id = saved["command"].asString();
    if (!id.empty())
    {
        m_reports.endedAs("netboot", id, outcome, code, {});
    }
}

} // namespace updraft::agent
