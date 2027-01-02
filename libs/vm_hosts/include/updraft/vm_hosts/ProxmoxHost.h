// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxHost.h                                                                       |
// | Description: Creates and runs virtual machines on a Proxmox VE server through its API.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Proxmox VE, the first host that is another machine: its REST API with a token of the owner's. A VM's number can be
// used again after it is deleted, so the agent knows a VM by its number and its hardware UUID together, and looks at
// both before it changes anything. Proxmox answers most calls with a task; a call here ends when its task has.

#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/ProxmoxApi.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmOther.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSettings.h"
#include "updraft/vm_hosts/VmSource.h"
#include "updraft/vm_hosts/VmSpace.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT ProxmoxHost : public VmHost
{
public:
    // `leave`: once true, a task still running is left to finish by itself (the agent is quitting).
    ProxmoxHost(VmSettings::Proxmox server, ProxmoxApi::Send send, std::function<bool()> leave = {},
                Pause pause = &VmHost::sleep)
        : m_server(std::move(server)),
          m_api(std::move(send)),
          m_leave(std::move(leave)),
          m_pause(std::move(pause))
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    VmCreated create(const VmCreate& c) override;

    std::string imageRefusal(const VmSettings::Image& image) const override;

    std::string imageOf(const VmSettings::Image& image) const override { return image.proxmox; }

    std::string start(const std::string& id) override { return act(id, "start"); }

    std::string stop(const std::string& id) override { return act(id, "stop"); }

    std::string shutdownUnsupported() const override { return {}; }

    // Its task ends with the VM off, or after the time it was given.
    std::string shutDown(const std::string& id) override
    {
        return act(id, "shutdown", { { "timeout", "240" }, { "forceStop", "0" } });
    }

    std::string resetUnsupported() const override { return {}; }

    std::string reset(const std::string& id) override { return act(id, "reset"); }

    std::string suspend(const std::string& id) override;

    std::string resume(const std::string& id) override { return act(id, "start"); }

    std::string remove(const std::string& id) override;
    VmPower power(const std::string& id) override;
    VmSource source(const std::string& id) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;

    std::string adoptUnsupported() const override { return {}; }

    std::string adopt(const VmOther& vm, std::string* why) override;

    // Whether a VM's own storage can do it is asked when one is taken.
    std::string snapshotsUnsupported() const override { return {}; }

    std::optional<std::vector<std::string>> snapshots(const std::string& id, std::string* why) override;
    std::string takeSnapshot(const std::string& id, const std::string& name) override;
    std::string revertTo(const std::string& id, const std::string& name) override;
    std::string deleteSnapshot(const std::string& id, const std::string& name) override;
    std::optional<VmSpace> space(const std::string& id) override;

    std::string picturesUnsupported() const override { return "Proxmox gives no pictures to an API token"; }

    struct Id
    {
        int vmid = 0;
        std::string uuid;
    };

    static std::optional<Id> idFrom(std::string_view text); // "105/<uuid>"
    static std::string idText(int vmid, const std::string& uuid);
    static VmPower powerFrom(const base::Json& current);
    static bool validNetwork(std::string_view network); // <bridge> | <bridge>:<vlan tag>
    static bool validImage(std::string_view volume);    // <storage>:import/<file>.qcow2, .raw or .vmdk

private:
    struct Place
    {
        std::string path;
        std::string node;
        std::string error;
        base::Json config;
    }; // path: /nodes/<node>/qemu/<vmid>

    Place find(const std::string& id) const;
    // Every snapshot of the VM at `path`, without "current", which is how Proxmox lists the VM itself.
    std::optional<std::vector<base::Json>> snapshotsAt(const std::string& path, std::string* why) const;
    std::string act(const std::string& id, const std::string& verb, const ProxmoxApi::Form& form = {});
    std::string finished(const ProxmoxApi::Reply& started, const std::string& what, int minutes) const;

    std::string nodePath() const { return "/nodes/" + m_server.node; }

    std::string nameTaken(const std::string& name) const;
    std::string wrongArch(const std::string& arch) const;
    ProxmoxApi::Form specForm(const VmCreate& c, const std::string& uuid) const;
    VmCreated fromSpec(const VmCreate& c);
    ProxmoxApi::Form cloneForm(int vmid, const std::string& name) const;
    VmCreated fromTemplate(const VmCreate& c);
    // Where the original is: its path, or why it cannot be copied. A copy is made on the node its original is on.
    std::string original(const VmCreate& c, std::string* path) const;
    static bool goesOn(const std::string& why); // Proxmox may still be at it
    std::string notATemplate(const std::string& path) const;
    std::string setCard(const std::string& path, const base::Json& config,
                        const VmCreate& c) const; // its one network card
    std::string freeNumber(int* vmid) const;
    VmSettings::Proxmox m_server;
    ProxmoxApi m_api;
    std::function<bool()> m_leave;
    Pause m_pause;
};

} // namespace updraft::vm_hosts
