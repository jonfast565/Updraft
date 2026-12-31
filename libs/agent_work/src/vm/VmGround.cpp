#include "VmGround.h"

#include <algorithm>

namespace updraft::agent
{

vm_hosts::VmHost* VmGround::host(const std::string& hypervisor) const
{
    const auto it = m_options.hosts.find(hypervisor);

    return it == m_options.hosts.end() ? nullptr : it->second.get();
}

bool VmGround::isOn(const std::string& hypervisor) const
{
    const auto& on = m_options.config.hypervisors;

    return std::ranges::find(on, hypervisor) != on.end();
}

bool VmGround::mayDrive(const std::string& hypervisor) const
{
    return m_options.userScope || fleet::Vms::overNetwork(hypervisor);
}

// A template does not say; it runs here, so it is taken to be the host's own.
std::string VmGround::archOf(const fleet::VmEntry& e)
{
    return e.spec ? e.spec->arch : VmRunner::nativeArch();
}

} // namespace updraft::agent
