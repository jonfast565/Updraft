// +--------------------------------------------------------------------------------------------------+
// | File:        NewBridge.h                                                                         |
// | Description: A bridge that proxmox-setup adds to /etc/network/interfaces.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PveChanges.h"
#include "updraft/agent_work/ProxmoxSetup.h"

#include <string>

namespace updraft::agent
{

// A bridge that proxmox-setup adds to /etc/network/interfaces. All answer "" or why not.
class NewBridge
{
public:
    NewBridge(std::string name, const std::string& interfaces, const std::string& sysNet)
        : m_name(std::move(name)),
          m_interfaces(interfaces),
          m_sysNet(sysNet)
    {}

    // Nothing here may take an address range or a pending change away from the owner.
    std::string check(const ProxmoxSetup::Subnet& net, const std::string& natOut,
                      const vm_hosts::VmHost::Exec& exec) const;
    // Only this bridge is brought up; the file is put back when that fails.
    std::string add(const std::string& stanza, PveChanges changes, bool dryRun) const;

private:
    std::string m_name;
    const std::string& m_interfaces;
    const std::string& m_sysNet;
};

} // namespace updraft::agent
