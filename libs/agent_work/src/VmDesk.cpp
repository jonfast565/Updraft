#include "updraft/agent_work/VmDesk.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/agent_config/NetbootConfig.h"
#include "updraft/agent_work/ProxmoxBuilds.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Time.h"
#include "updraft/build_pool/GitHubRunners.h"
#include "updraft/state/StateDb.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace updraft::agent
{

VmDesk::VmDesk(const AgentConfig& config, StateDb& db, io::Scheduler& scheduler, CommandReports& reports, Host host)
    : m_config(config),
      m_db(db),
      m_scheduler(scheduler),
      m_reports(reports),
      m_host(std::move(host))
{}

std::string VmDesk::refusal(const fleet::Vms& vms) const
{
    if (!m_config.vms.enabled)
    {
        return "vms-off";
    }

    if (std::ranges::any_of(vms.vms, &VmDesk::isForPool))
    {
        return poolRefusal(vms);
    }

    return m_runner ? m_runner->refusal(vms) : "start";
}

bool VmDesk::start(const fleet::Command& command)
{
    if (!refusal(command.vms).empty())
    {
        return false;
    }

    if (isForPool(command.vms.vms.front()))
    {
        pausePools(command);
        return true;
    }

    return m_runner->start(command.id, command.vms);
}

bool VmDesk::isForPool(const fleet::VmEntry& e)
{
    return fleet::Vms::isForPool(e.op);
}

std::string VmDesk::poolRefusal(const fleet::Vms& vms) const
{
    if (!std::ranges::all_of(vms.vms, &VmDesk::isForPool))
    {
        return "pools-alone";
    }

    const auto isKnown = [this](const fleet::VmEntry& e)
    {
        return m_pools && m_pools->has(e.name);
    };

    return std::ranges::all_of(vms.vms, isKnown) ? "" : "no-pool";
}

std::map<std::string, bool> VmDesk::pausedPools() const
{
    std::map<std::string, bool> out;

    const auto kept = base::Json::parse(m_db.setting("vms.paused_pools"));
    for (const base::Json& name : kept ? kept->array() : base::Json::Array{})
    {
        out[name.asString()] = true;
    }

    return out;
}

// Written down at once, so that it holds also when the agent ends before its keeper has heard of it.
void VmDesk::pausePools(const fleet::Command& command)
{
    std::map<std::string, bool> paused = pausedPools();

    for (const fleet::VmEntry& e : command.vms.vms)
    {
        const bool on = e.op == fleet::VmEntry::Op::PausePool;

        paused[e.name] = on;
        m_pools->pause(e.name, on);
        m_host.record("info", "build pool " + e.name + (on ? " paused" : " goes on") + " (command " + command.id + ")");
    }

    base::Json names = base::Json::Array{};

    for (const auto& [name, on] : paused)
    {
        if (on)
        {
            names.push(name);
        }
    }

    m_db.setSetting("vms.paused_pools", names.dump());
    m_reports.endedAs("vm", command.id, "applied", {}, {});
}

// Also without a pool in the settings, or with vms off, as long as VMs are left: those go.
void VmDesk::beginPools()
{
    const std::string file = m_config.stateDir + "/pools.json";
    const bool isOn = m_config.vms.enabled && !m_config.pools.empty();

    if (m_config.vms.proxmox.url.empty() || (!isOn && !PoolKeeper::isLeft(file)))
    {
        return;
    }

    PoolKeeper::Options options;
    options.pools = isOn ? m_config.pools : PoolKeeper::Pools();
    options.file = file;
    options.hasKey = m_config.gitHubApp.isSet();
    options.paused = pausedPools();

    const auto makeHost = [settings = m_config.vms](std::function<bool()> leave)
    {
        return std::make_unique<ProxmoxBuilds>(settings, vm_hosts::ProxmoxApi::overHttps(settings.proxmox),
                                               std::move(leave));
    };

    const auto makeRunners = [app = m_config.gitHubApp]
    {
        return std::make_unique<build_pool::GitHubRunners>(app, build_pool::GitHubRunners::overHttps(),
                                                           &base::Time::now);
    };

    m_pools = std::make_unique<PoolKeeper>(m_scheduler, std::move(options),
                                           PoolKeeper::Host
                                           {
                                               m_host.changed,
                                               m_host.record
                                           }, makeHost, makeRunners);
    m_pools->begin();
}

// The iPXE loaders a VM's boot disk may carry: the owner's netboot pins, by architecture, when the file in the
// downloads folder still has the pinned hash.
std::map<std::string, std::string> VmDesk::loaders() const
{
    std::map<std::string, std::string> out;
    const NetbootConfig& config = m_config.netboot;

    if (!config.enabled)
    {
        return out;
    }

    for (const auto& [arch, pin] : { std::pair{ "arm64", config.ipxeArm64 }, std::pair{ "amd64", config.ipxeEfi } })
    {
        if (pin.empty())
        {
            continue;
        }

        const std::string path = base::Fs::utf8(base::Fs::path(m_config.downloads.dir) / pin.name);
        const auto digest = base::Sha256::file(path);
        if (digest && base::Crypto::toHex(*digest) == pin.sha256)
        {
            out[arch] = path;
        }
    }

    return out;
}

void VmDesk::bootChanged()
{
    if (m_runner)
    {
        m_runner->setBoot(m_config.netboot.baseUrl() + "/boot.ipxe", loaders());
    }
}

void VmDesk::begin()
{
    beginPools();

    if (!m_config.vms.enabled)
    {
        m_db.setSetting("vms.running", {});
        return;
    }

    VmRunner::Options options;
    options.config = m_config.vms;
    options.userScope = m_config.scope == Scope::User;
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;

    const NetbootConfig& config = m_config.netboot;
    if (config.enabled && !config.address.empty())
    {
        options.bootUrl = config.baseUrl() + "/boot.ipxe"; // none yet: a boot helper has still to name the network
    }

    options.ipxeFor = loaders();

    VmRunner::Host host;

    host.chunk = [this](const std::string& id, const ScriptChunk& c)
    {
        m_reports.output(id, c);
    };

    host.result =
        [this](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        m_reports.endedAs("vm", id, outcome, code, detail);
        m_host.changed();
    };

    host.save = [this](const std::string& registry)
    {
        m_db.setSetting("vms.registry", registry);
    };

    host.running = [this](const std::string& id)
    {
        m_db.setSetting("vms.running", id);
    };

    host.log = m_host.record;

    m_runner =
        std::make_unique<VmRunner>(m_scheduler, std::move(options), std::move(host), m_db.setting("vms.registry"));
    m_runner->resume(m_db.setting("vms.running"));
    m_runner->look();
}

} // namespace updraft::agent
