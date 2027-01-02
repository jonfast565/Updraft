// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxServer.h                                                                     |
// | Description: A Proxmox server as its owner set it up: where one VM is, with proof that it is     |
// |              that one, and waiting for what was begun.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/ProxmoxApi.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <functional>
#include <string>

namespace updraft::vm_hosts
{

// A Proxmox server as its owner set it up: where one VM is, with proof that it is that one, and waiting for what was
// begun. What is done with VMs is said by who uses it.
class UPDRAFT_VM_HOSTS_EXPORT ProxmoxServer
{
public:
    ProxmoxServer(VmSettings::Proxmox settings, ProxmoxApi::Send send, std::function<bool()> leave, VmHost::Pause pause)
        : m_settings(std::move(settings)),
          m_api(std::move(send)),
          m_leave(std::move(leave)),
          m_pause(std::move(pause))
    {}

    struct Place
    {
        std::string path; // /nodes/<node>/qemu/<vmid>
        std::string node;
        std::string error;
        base::Json config;
        bool gone = false; // with an error: the server was asked, and doesn't have this VM
    };

    Place find(const std::string& id) const;
    // "" once the task that `started` names is done, or why it isn't.
    std::string finished(const ProxmoxApi::Reply& started, const std::string& what, int minutes) const;

    const ProxmoxApi& api() const { return m_api; }

    const VmSettings::Proxmox& settings() const { return m_settings; }

private:
    VmSettings::Proxmox m_settings;
    ProxmoxApi m_api;
    std::function<bool()> m_leave;
    VmHost::Pause m_pause;
};

} // namespace updraft::vm_hosts
