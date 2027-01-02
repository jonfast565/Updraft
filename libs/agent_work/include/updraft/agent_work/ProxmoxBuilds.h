// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxBuilds.h                                                                     |
// | Description: Build VMs on a Proxmox server: linked copies of a template, and a word to the       |
// |              service in them by way of Proxmox's guest agent, so that nothing has to reach a VM  |
// |              over the network.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/Export.h"
#include "updraft/build_pool/BuildHost.h"
#include "updraft/vm_hosts/ProxmoxApi.h"
#include "updraft/vm_hosts/ProxmoxHost.h"
#include "updraft/vm_hosts/ProxmoxServer.h"
#include "updraft/vm_hosts/VmSettings.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// Build VMs on a Proxmox server: linked copies of a template, and a word to the service in them by way of Proxmox's
// guest agent, so that nothing has to reach a VM over the network.
class UPDRAFT_AGENT_WORK_EXPORT ProxmoxBuilds : public build_pool::BuildHost
{
public:
    ProxmoxBuilds(vm_hosts::VmSettings settings, const vm_hosts::ProxmoxApi::Send& send, std::function<bool()> leave,
                  const vm_hosts::VmHost::Pause& pause = &vm_hosts::VmHost::sleep);

    Found find(const std::string& name) override;
    Power power(const std::string& id) override;
    std::string copy(const std::string& name, const build_pool::PoolSettings& pool, std::string* why) override;
    std::string start(const std::string& id) override;
    std::string remove(const std::string& id) override;
    bool answers(const std::string& id) override;
    std::string give(const std::string& id, const std::string& registration) override;
    std::int64_t freeGib() override;

    // Where the service in the template looks for its registration (tools/build-templates). Windows takes it, too.
    static constexpr const char* kUnixFile = "/run/updraft-build/registration";
    static constexpr const char* kWindowsFile = "C:\\ProgramData\\UpdraftBuild\\registration";

private:
    Power powerAt(const std::string& path) const;
    static bool isWindows(const base::Json& config);

    vm_hosts::VmSettings m_settings;
    vm_hosts::ProxmoxServer m_on;
    vm_hosts::ProxmoxHost m_host;
};

} // namespace updraft::agent
