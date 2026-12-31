#include "updraft/vm_hosts/VmHosts.h"

#include "updraft/vm_hosts/FusionHost.h"
#include "updraft/vm_hosts/HyperVHost.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/QemuHost.h"
#include "updraft/vm_hosts/TartHost.h"
#include "updraft/vm_hosts/UtmHost.h"
#include "updraft/vm_hosts/VirtualBoxHost.h"

namespace updraft::vm_hosts
{

const std::vector<VmHostKind>& VmHosts::all()
{
    static const std::vector<VmHostKind> list =
    {
        {
            "fusion",
            &FusionHost::real,
            &FusionHost::validNetwork,
            "nat, hostonly, bridged or vmnetN"
        },
        {
            "utm",
            &UtmHost::real,
            &UtmHost::validNetwork,
            "shared, host or bridged:<interface>"
        },
        {
            "libvirt",
            &LibvirtHost::real,
            &LibvirtHost::validNetwork,
            "user or bridge:<interface>"
        },
        {
            "hyperv",
            &HyperVHost::real,
            &HyperVHost::validSwitch,
            "a virtual switch's name"
        },
        {
            "tart",
            &TartHost::real,
            &TartHost::validNetwork,
            "shared, host or bridged:<interface>"
        },
        {
            "virtualbox",
            &VirtualBoxHost::real,
            &VirtualBoxHost::validNetwork,
            "nat, or natnetwork:, hostonly:, hostonlynet: or bridged: and a name"
        },
        {
            "proxmox",
            &ProxmoxHost::real,
            &ProxmoxHost::validNetwork,
            "a bridge, or <bridge>:<vlan tag>"
        },
        {
            "qemu",
            &QemuHost::real,
            &QemuHost::validNetwork,
            "user"
        }
    };

    return list;
}

std::shared_ptr<VmHost> VmHosts::real(std::string_view name, const VmSettings& settings, const VmHostKind::Leave& leave)
{
    for (const VmHostKind& kind : all())
    {
        if (name == kind.name)
        {
            return kind.real(settings, leave);
        }
    }

    return nullptr;
}

std::map<std::string, std::shared_ptr<VmHost>> VmHosts::allReal(const VmSettings& settings,
                                                                const VmHostKind::Leave& leave)
{
    std::map<std::string, std::shared_ptr<VmHost>> hosts;

    for (const VmHostKind& kind : all())
    {
        hosts[kind.name] = kind.real(settings, leave);
    }

    return hosts;
}

} // namespace updraft::vm_hosts
