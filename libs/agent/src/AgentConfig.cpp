#include "updraft/agent/AgentConfig.h"

#include "ConfigReader.h"
#include "updraft/agent/DiskImage.h"
#include "updraft/agent/HyperVHost.h"
#include "updraft/agent/ProxmoxHost.h"
#include "updraft/agent/QemuHost.h"
#include "updraft/agent/TartHost.h"
#include "updraft/agent/VirtualBoxHost.h"
#include "updraft/agent/WakeLine.h"
#include "updraft/base/Idn.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/bundle/OwnFile.h"
#include "updraft/certs/Certificate.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet/Wake.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/EnrolCode.h"

namespace updraft::agent
{

using base::Json;

// Anything but an object reads as an empty one (and then fails for what is missing).
std::optional<AgentConfig> AgentConfig::fromJson(std::string_view json, std::string* error)
{
    std::string why;
    const auto doc = Json::parse(json, &why);

    if (!doc)
    {
        if (error)
        {
            *error = "config is not valid JSON: " + why;
        }

        return std::nullopt;
    }

    const Json root = doc->isObject() ? *doc : Json(Json::Object{});

    return ConfigReader(root).read(error);
}

std::vector<std::string> AgentConfig::audiences() const
{
    std::vector<std::string> all = hostGroups;

    all.insert(all.end(), categories.begin(), categories.end());
    return all;
}

const std::string& AgentConfig::Vms::Network::on(const std::string& hypervisor) const
{
    static const std::string none;

    if (hypervisor == "fusion")
    {
        return fusion;
    }

    if (hypervisor == "utm")
    {
        return utm;
    }

    if (hypervisor == "libvirt")
    {
        return libvirt;
    }

    if (hypervisor == "hyperv")
    {
        return hyperv;
    }

    if (hypervisor == "tart")
    {
        return tart;
    }

    if (hypervisor == "virtualbox")
    {
        return virtualbox;
    }

    if (hypervisor == "qemu")
    {
        return qemu;
    }

    return hypervisor == "proxmox" ? proxmox : none;
}

} // namespace updraft::agent
