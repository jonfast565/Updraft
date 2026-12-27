#include "updraft/fleet/GuestTools.h"

#include "HypervisorName.h"
#include "updraft/fleet/BootProfile.h"

namespace updraft::fleet
{

namespace
{

const HypervisorName kHypervisors[] =
{
    {
        BootProfile::Hypervisor::None,
        "none",
        {}
    },
    {
        BootProfile::Hypervisor::Vmware,
        "vmware",
        { "open-vm-tools" }
    },
    {
        BootProfile::Hypervisor::Qemu,
        "qemu",
        { "qemu-guest-agent", "spice-vdagent" }
    }
};

}

std::vector<std::string> GuestTools::packages(BootProfile::Hypervisor h)
{
    for (const auto& e : kHypervisors)
    {
        if (e.h == h)
        {
            return e.tools;
        }
    }

    return {};
}

std::vector<BootProfile::Hypervisor> GuestTools::hypervisors()
{
    std::vector<BootProfile::Hypervisor> out;

    for (const auto& e : kHypervisors)
    {
        out.push_back(e.h);
    }

    return out;
}

std::string GuestTools::hypervisorName(BootProfile::Hypervisor h)
{
    for (const auto& e : kHypervisors)
    {
        if (e.h == h)
        {
            return e.name;
        }
    }

    return {};
}

std::optional<BootProfile::Hypervisor> GuestTools::hypervisorFromName(std::string_view name)
{
    for (const auto& e : kHypervisors)
    {
        if (name == e.name)
        {
            return e.h;
        }
    }

    return std::nullopt;
}

} // namespace updraft::fleet
