#include "updraft/agent_work/ProxmoxBuilds.h"

#include "updraft/vm_hosts/ProxmoxConfig.h"

#include <vector>

namespace updraft::agent
{

using base::Json;
using build_pool::PoolSettings;
using vm_hosts::ProxmoxConfig;
using vm_hosts::ProxmoxHost;
using vm_hosts::VmPower;

ProxmoxBuilds::ProxmoxBuilds(vm_hosts::VmSettings settings, const vm_hosts::ProxmoxApi::Send& send,
                             std::function<bool()> leave, const vm_hosts::VmHost::Pause& pause)
    : m_settings(std::move(settings)),
      m_on(m_settings.proxmox, send, leave, pause),
      m_host(m_settings.proxmox, send, leave, pause)
{}

build_pool::BuildHost::Power ProxmoxBuilds::powerAt(const std::string& path) const
{
    const auto now = m_on.api().get(path + "/status/current");
    const VmPower power = now.ok() ? ProxmoxHost::powerFrom(now.data) : VmPower::Unknown;

    return power == VmPower::Running ? Power::On : power == VmPower::Unknown ? Power::Unknown : Power::Off;
}

// The node's own list has a new VM's name at once. An empty one proves nothing: the templates are always there for a
// token that still has its rights.
build_pool::BuildHost::Found ProxmoxBuilds::find(const std::string& name)
{
    const std::string node = "/nodes/" + m_settings.proxmox.node + "/qemu";
    const auto all = m_on.api().get(node);

    if (!all.ok() || !all.data.isArray() || all.data.array().empty())
    {
        return {};
    }

    std::vector<std::string> numbers;

    for (const Json& vm : all.data.array())
    {
        if (vm["name"].asString() == name)
        {
            numbers.push_back(ProxmoxConfig::textOf(vm["vmid"]));
        }
    }

    if (numbers.empty())
    {
        return { Power::Gone, {} };
    }

    const auto number = ProxmoxConfig::number(numbers.front(), ProxmoxConfig::kLowestVmid, ProxmoxConfig::kHighestVmid);

    if (numbers.size() > 1 || !number)
    {
        return {};
    }

    const std::string path = node + "/" + std::to_string(*number);
    const auto config = m_on.api().get(path + "/config");
    const std::string uuid = config.ok() && config.data["name"].asString() == name
                                 ? ProxmoxConfig::uuidFrom(config.data["smbios1"].asString())
                                 : std::string();

    // one that is still being copied has a lock, and can't be told from the template by its disks yet
    if (uuid.empty() || config.data.contains("lock"))
    {
        return {};
    }

    return { powerAt(path), ProxmoxHost::idText(*number, uuid) };
}

build_pool::BuildHost::Power ProxmoxBuilds::power(const std::string& id)
{
    const auto vm = m_on.find(id);

    return vm.error.empty() ? powerAt(vm.path) : vm.gone ? Power::Gone : Power::Unknown;
}

std::string ProxmoxBuilds::copy(const std::string& name, const PoolSettings& pool, std::string* why)
{
    const auto source = m_settings.templates.find(pool.templateName);
    const auto network = m_settings.networks.find(pool.network);

    if (source == m_settings.templates.end() || network == m_settings.networks.end() ||
        network->second.on("proxmox").empty())
    {
        *why = "the template or the network of this pool is not in this machine's settings";

        return {};
    }

    vm_hosts::VmCreate c;
    c.entry.name = name;
    c.entry.templateName = pool.templateName;
    c.entry.network = pool.network;
    c.templateRef = source->second;
    c.network = network->second;
    c.linked = true;
    c.cpus = pool.cpus;
    c.memoryMib = pool.memoryMib;
    const auto made = m_host.create(c);
    *why = made.error;

    return made.error.empty() ? made.id : std::string(); // a half made one is found again by its name
}

std::string ProxmoxBuilds::start(const std::string& id)
{
    return m_host.start(id);
}

std::string ProxmoxBuilds::remove(const std::string& id)
{
    return m_host.remove(id);
}

bool ProxmoxBuilds::answers(const std::string& id)
{
    const auto vm = m_on.find(id);

    return vm.error.empty() && m_on.api().post(vm.path + "/agent/ping").ok();
}

bool ProxmoxBuilds::isWindows(const Json& config)
{
    return config["ostype"].asString().starts_with("w");
}

std::string ProxmoxBuilds::give(const std::string& id, const std::string& registration)
{
    const auto vm = m_on.find(id);

    if (!vm.error.empty())
    {
        return vm.error;
    }

    const std::string file = isWindows(vm.config) ? kWindowsFile : kUnixFile;

    return m_on.api().post(vm.path + "/agent/file-write", { { "file", file }, { "content", registration } }).error;
}

std::int64_t ProxmoxBuilds::freeGib()
{
    const auto room =
        m_on.api().get("/nodes/" + m_settings.proxmox.node + "/storage/" + m_settings.proxmox.storage + "/status");
    const auto free = room.data["avail"].integer();

    return room.ok() && free ? *free / (std::int64_t(1) << 30) : -1;
}

} // namespace updraft::agent
