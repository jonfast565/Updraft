#include "updraft/vm_hosts/VmSettings.h"

namespace updraft::vm_hosts
{

const std::string& VmSettings::Network::on(const std::string& hypervisor) const
{
    static const std::string none;
    const auto it = places.find(hypervisor);

    return it == places.end() ? none : it->second;
}

} // namespace updraft::vm_hosts
