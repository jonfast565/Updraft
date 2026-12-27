#include "updraft/fleet/BootPlaceholders.h"

#include "Filled.h"
#include "updraft/fleet/BootProfile.h"

#include <algorithm>
#include <cstddef>

namespace updraft::fleet
{

namespace
{

const Filled kFilled[] =
{
    {
        "hostname",
        "the machine's host name",
        {}
    },
    {
        "mac",
        "its MAC address",
        {}
    },
    {
        "server",
        "the boot server's address",
        {}
    },
    {
        "done_url",
        "called last: the machine is done",
        {}
    },
    {
        "guest_tools",
        "installs the hypervisor's guest tools",
        {}
    },
    {
        "agent_install",
        "installs the Updraft agent",
        {}
    },
    {
        "first_boot_url",
        "what it runs at its first start",
        BootProfile::Kind::Proxmox
    },
    {
        "disk",
        "the largest disk",
        BootProfile::Kind::Windows
    }
};

}

std::vector<BootPlaceholders::Placeholder> BootPlaceholders::of(BootProfile::Kind kind)
{
    std::vector<Placeholder> out;

    for (const Filled& f : kFilled)
    {
        if (!f.only || *f.only == kind)
        {
            out.push_back({ f.name, f.about });
        }
    }

    return out;
}

std::vector<std::string> BootPlaceholders::unknown(BootProfile::Kind kind, std::string_view config)
{
    const auto known = of(kind);
    std::vector<std::string> out;

    for (std::size_t at = config.find("{{"); at != std::string_view::npos; at = config.find("{{", at + 2))
    {
        const std::size_t end = config.find("}}", at + 2);

        if (end == std::string_view::npos)
        {
            break;
        }

        const std::string name(config.substr(at + 2, end - at - 2));

        if (name.empty() || name.size() > 64 || name.find_first_of("{}\r\n") != std::string::npos)
        {
            continue;
        }

        const auto hasName = [&](const Placeholder& p)
        {
            return p.name == name;
        };

        const bool fills = std::any_of(known.begin(), known.end(), hasName);
        if (!fills && std::find(out.begin(), out.end(), name) == out.end())
        {
            out.push_back(name);
        }
    }

    return out;
}

bool BootPlaceholders::callsBack(BootProfile::Kind kind, std::string_view config)
{
    return config.find("{{done_url}}") != std::string_view::npos ||
           (kind == BootProfile::Kind::Proxmox && config.find("{{first_boot_url}}") != std::string_view::npos);
}

} // namespace updraft::fleet
