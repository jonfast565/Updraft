// +--------------------------------------------------------------------------------------------------+
// | File:        VmSourceFinder.h                                                                    |
// | Description: The VM a new one is a copy of, and whether it can be copied now.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/VmRunner.h"
#include "VmStep.h"

#include <optional>
#include <vector>

namespace updraft::agent
{

// The VM a new one is a copy of, and whether it can be copied now. A returned step says what went wrong.
class VmSourceFinder
{
public:
    VmSourceFinder(const VmRunner::Options& options, const std::vector<OwnedVm>& view)
        : m_options(options),
          m_view(view)
    {}

    std::optional<VmStep> find(vm_hosts::VmHost& host, const fleet::VmEntry& entry, vm_hosts::VmCreate* order,
                               bool* seeded) const;
    // The one VM of the host that its hypervisor shows under `name`; `none` is the code when there is no such VM.
    static std::optional<VmStep> named(vm_hosts::VmHost& host, const std::string& name, const std::string& none,
                                       vm_hosts::VmOther* out);
    static VmStep about(const std::string& name, const std::string& code, const std::string& detail = {});

private:
    std::optional<VmStep> other(vm_hosts::VmHost& host, const fleet::VmEntry& e, vm_hosts::VmCreate* c) const;
    std::optional<VmStep> problem(vm_hosts::VmHost& host, const OwnedVm& source) const;
    std::optional<VmStep> problem(vm_hosts::VmPower power, const vm_hosts::VmSource& size) const;

    const VmRunner::Options& m_options;
    const std::vector<OwnedVm>& m_view; // what a command may see of the agent's own
};

} // namespace updraft::agent
