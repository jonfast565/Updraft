// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxAdopt.h                                                                      |
// | Description: Gives the agent's user on a Proxmox VE server the rights to run VMs somebody else   |
// |              made, and none to delete them.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// `updraftd proxmox-setup --adopt 105`, run by root on a Proxmox VE server: lets the agent run a VM it did not make,
// and not delete it. That is Proxmox's to enforce: the role for such a VM has no right to remove it or to change what
// it is.

#include "updraft/agent_work/Export.h"
#include "updraft/base/Json.h"
#include "updraft/vm_hosts/VmHost.h"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent
{

// Gives the agent's user on a Proxmox VE server the rights to run VMs somebody else made, and none to delete them.
class UPDRAFT_AGENT_WORK_EXPORT ProxmoxAdopt
{
public:
    using Log = std::function<void(const std::string& line)>;

    ProxmoxAdopt(bool dryRun, vm_hosts::VmHost::Exec exec, Log log)
        : m_dryRun(dryRun),
          m_exec(std::move(exec)),
          m_log(std::move(log))
    {}

    // `vms`: numbers with commas between. The config file's text in, the new text out, which lets the agent take them
    // over; nullopt and why when it cannot be done.
    std::optional<std::string> run(const std::string& config, const std::string& vms, std::string* why);

private:
    struct Vm
    {
        std::string number;
        std::set<std::string> storages;
    };

    static std::optional<std::vector<std::string>> numbers(const std::string& text);
    std::string look(const std::string& pool, Vm* vm) const; // "" or why this one can't be given to the agent
    std::string give(const std::string& user, const Vm& vm);
    std::string makeRoles();
    std::string change(const std::string& program, const std::vector<std::string>& args);

    bool m_dryRun;
    vm_hosts::VmHost::Exec m_exec;
    Log m_log;
};

} // namespace updraft::agent
