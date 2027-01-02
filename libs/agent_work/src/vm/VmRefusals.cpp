#include "VmRefusals.h"

#include "VmRecord.h"

#include <algorithm>

namespace updraft::agent
{

using Op = fleet::VmEntry::Op;

std::string VmRefusals::command(const fleet::Vms& vms) const
{
    if (!m_options.config.enabled)
    {
        return "vms-off";
    }

    int creates = 0;
    for (const fleet::VmEntry& e : vms.vms)
    {
        const std::string why = e.op == Op::Create ? create(e, &creates) : e.op == Op::Adopt ? adopt(e) : owned(e);
        if (!why.empty())
        {
            return why;
        }
    }

    return {};
}

std::string VmRefusals::picture(const std::string& name) const
{
    if (!m_options.config.enabled)
    {
        return "vms-off";
    }

    if (!m_options.config.pictures)
    {
        return "pictures-off";
    }

    const OwnedVm* vm = VmRecord::find(m_owned, name);

    if (!vm)
    {
        return "not-ours";
    }

    if (!m_ground.mayDrive(vm->hypervisor))
    {
        return "needs-user";
    }

    const vm_hosts::VmHost* host = m_ground.host(vm->hypervisor);

    if (!host || !m_ground.isOn(vm->hypervisor))
    {
        return "hypervisor-off";
    }

    return host->picturesUnsupported().empty() ? "" : "pictures-unsupported";
}

std::string VmRefusals::image(const fleet::VmEntry& e) const
{
    const auto it = m_options.config.images.find(e.image);
    const vm_hosts::VmHost* host = m_ground.host(e.hypervisor);

    if (it == m_options.config.images.end())
    {
        return "image";
    }

    return host ? host->imageRefusal(it->second) : "hypervisor-off";
}

std::string VmRefusals::source(const fleet::VmEntry& e) const
{
    if (!e.image.empty())
    {
        return image(e);
    }

    if (!e.fromVm.empty())
    {
        return m_options.config.copyAny ? "" : "copy-off";
    }

    if (!e.templateName.empty())
    {
        return m_options.config.templates.contains(e.templateName) ? "" : "template";
    }

    if (e.copyOf.empty())
    {
        return {};
    }

    const OwnedVm* from = VmRecord::find(m_owned, e.copyOf);

    if (!from)
    {
        return "no-source";
    }

    if (from->adopted && !m_options.config.copyAny)
    {
        return "copy-off"; // what is in it is not the agent's
    }

    return from->hypervisor == e.hypervisor ? "" : "source-hypervisor";
}

std::string VmRefusals::create(const fleet::VmEntry& e, int* creates) const
{
    const vm_hosts::VmSettings& vms = m_options.config;

    if (!m_ground.mayDrive(e.hypervisor))
    {
        return "needs-user";
    }

    if (!m_ground.isOn(e.hypervisor))
    {
        return "hypervisor-off";
    }

    if (fleet::Vms::isBuildName(e.name) || fleet::Vms::isBuildName(e.fromVm))
    {
        return "build-vm";
    }

    if (const std::string why = source(e); !why.empty())
    {
        return why;
    }

    const auto net = vms.networks.find(e.network);
    if (net == vms.networks.end() || net->second.on(e.hypervisor).empty())
    {
        return "network";
    }

    if (VmRecord::find(m_owned, e.name))
    {
        return "exists";
    }

    if (e.spec &&
        (e.spec->memoryMib > vms.maxMemoryMib || e.spec->diskGib > vms.maxDiskGib || e.spec->cpus > vms.maxCpus))
    {
        return "limit";
    }

    if (int(std::ranges::count(m_owned, false, &OwnedVm::adopted)) + ++*creates > vms.maxVms)
    {
        return "limit";
    }

    const std::string arch = VmGround::archOf(e);

    if (fleet::Vms::hostArchOnly(e.hypervisor) && arch != VmRunner::nativeArch())
    {
        return "arch";
    }

    if (e.boot == "ipxe-disk" && (m_options.bootUrl.empty() || !m_options.ipxeFor.contains(arch)))
    {
        return "boot";
    }

    return {};
}

std::string VmRefusals::adopt(const fleet::VmEntry& e) const
{
    if (!m_options.config.manageOthers)
    {
        return "adopt-off";
    }

    if (!m_ground.mayDrive(e.hypervisor))
    {
        return "needs-user";
    }

    const vm_hosts::VmHost* host = m_ground.host(e.hypervisor);

    if (!host || !m_ground.isOn(e.hypervisor))
    {
        return "hypervisor-off";
    }

    if (!host->adoptUnsupported().empty())
    {
        return "adopt-unsupported";
    }

    if (fleet::Vms::isBuildName(e.name) || fleet::Vms::isBuildName(e.fromVm))
    {
        return "build-vm";
    }

    return VmRecord::find(m_owned, e.name) ? "exists" : "";
}

// What being permanent, or somebody else's, keeps from being done. To let go of a VM is always allowed.
std::string VmRefusals::kept(const fleet::VmEntry& e, const OwnedVm& vm) const
{
    if (e.op == Op::Release)
    {
        return vm.permanent ? "" : "not-permanent";
    }

    if (vm.adopted && !m_options.config.manageOthers)
    {
        return "adopt-off";
    }

    return e.op == Op::Delete && vm.permanent ? "permanent" : "";
}

std::string VmRefusals::owned(const fleet::VmEntry& e) const
{
    const OwnedVm* vm = VmRecord::find(m_owned, e.name);

    if (!vm)
    {
        return "not-ours";
    }

    if (!m_ground.mayDrive(vm->hypervisor))
    {
        return "needs-user";
    }

    if (const std::string why = kept(e, *vm); !why.empty())
    {
        return why;
    }

    const bool power = e.op == Op::Shutdown || e.op == Op::Reset;
    if (!power && !fleet::Vms::usesSnapshot(e.op))
    {
        return {};
    }

    const vm_hosts::VmHost* host = m_ground.host(vm->hypervisor);

    if (!host || !m_ground.isOn(vm->hypervisor))
    {
        return "hypervisor-off";
    }

    if (e.op == Op::Shutdown)
    {
        return host->shutdownUnsupported().empty() ? "" : "shutdown-unsupported";
    }

    if (e.op == Op::Reset)
    {
        return host->resetUnsupported().empty() ? "" : "reset-unsupported";
    }

    if (m_options.config.maxSnapshots == 0)
    {
        return "snapshots-off";
    }

    return host->snapshotsUnsupported().empty() ? "" : "snapshots-unsupported";
}

} // namespace updraft::agent
