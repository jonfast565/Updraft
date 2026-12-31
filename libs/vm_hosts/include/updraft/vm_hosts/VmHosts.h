// +--------------------------------------------------------------------------------------------------+
// | File:        VmHosts.h                                                                           |
// | Description: Every hypervisor Updraft can drive: the same names as fleet::Vms::hypervisors(),    |
// |              each with the class that does it.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmHostKind.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::vm_hosts
{

// Every hypervisor Updraft can drive: the same names as fleet::Vms::hypervisors(), each with the class that does it.
class UPDRAFT_VM_HOSTS_EXPORT VmHosts
{
public:
    static const std::vector<VmHostKind>& all();
    // One of them through its own tools, whether they are installed or not; null for a name that is none.
    static std::shared_ptr<VmHost> real(std::string_view name, const VmSettings& settings,
                                        const VmHostKind::Leave& leave = {});
    static std::map<std::string, std::shared_ptr<VmHost>> allReal(const VmSettings& settings,
                                                                  const VmHostKind::Leave& leave);
};

} // namespace updraft::vm_hosts
