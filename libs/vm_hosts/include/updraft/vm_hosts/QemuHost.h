// +--------------------------------------------------------------------------------------------------+
// | File:        QemuHost.h                                                                          |
// | Description: On a Mac, runs plain QEMU virtual machines, each kept in a folder of the agent's.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// QEMU by itself, on a Mac (Homebrew's). A running VM is the `qemu-system-…` process, started apart from the agent so
// it goes on without it. QEMU keeps no list of VMs: each one is a folder of the agent's with its disk, its firmware's
// memory, its description and, while it runs, a control socket that only this user can open.

#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/QmpClient.h"
#include "updraft/vm_hosts/TartHost.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSettings.h"
#include "updraft/vm_hosts/VmSource.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT QemuHost : public VmHost
{
public:
    using Launch = TartHost::Launch;
    using Ask = std::function<QmpClient::Answer(const std::string& socket, const std::string& command,
                                                const base::Json& arguments)>;

    // `bin` is the folder of the qemu-system programs, with the firmware in ../share/qemu; `copy` runs what copies
    // whole disks.
    QemuHost(std::string bin, std::string qemuImg, Exec copy, Launch launch = processLaunch(),
             Ask ask = &QmpClient::ask, Pause pause = &VmHost::sleep)
        : m_bin(std::move(bin)),
          m_qemuImg(std::move(qemuImg)),
          m_copy(std::move(copy)),
          m_launch(std::move(launch)),
          m_ask(std::move(ask)),
          m_pause(std::move(pause))
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    VmCreated create(const VmCreate& c) override;

    std::string diskFormat() const override { return "qcow2"; }

    std::string start(const std::string& id) override;
    std::string stop(const std::string& id) override;

    std::string shutdownUnsupported() const override { return {}; }

    std::string shutDown(const std::string& id) override;

    std::string resetUnsupported() const override { return {}; }

    std::string reset(const std::string& id) override;

    std::string suspend(const std::string&) override
    {
        return "a plain QEMU VM cannot be suspended here; stop it instead";
    }

    std::string resume(const std::string& id) override { return start(id); }

    std::string remove(const std::string& id) override;
    VmPower power(const std::string& id) override;
    VmSource source(const std::string& id) override;

    std::string snapshotsUnsupported() const override { return "plain QEMU VMs have no snapshots here"; }

    std::string picturesUnsupported() const override { return {}; }

    std::string picture(const std::string& id, const std::string& file) override;

    // What a VM is: written beside its disk and read again at each start.
    struct Vm
    {
        std::string uuid;
        std::string mac;
        std::string arch;
        std::string guest;
        int cpus = 0;
        int memoryMib = 0;
        int diskGib = 0;
        bool bootDisk = false;
    };

    static std::string write(const Vm& vm);
    static std::optional<Vm> read(const std::string& json);
    // The whole command line but the program. `accelerated`: by Apple's hypervisor, for the Mac's own architecture.
    static std::vector<std::string> runArgs(const Vm& vm, const std::string& name, const std::string& folder,
                                            const std::string& firmware, bool accelerated);

    static bool validNetwork(std::string_view network) { return network == "user"; }

    static std::string defaultFolder();
    static Launch processLaunch();

private:
    std::string firmware(const std::string& arch, bool variables) const; // "" = QEMU's package brings none
    std::string program(const std::string& arch) const;
    std::string missing(const std::string& arch) const;
    std::string fill(const VmCreate& c, const std::string& folder, Vm* vm);
    std::string fillFromOriginal(const VmCreate& c, const std::string& folder, Vm* vm);
    std::string waitUntilRunning(const std::string& folder);
    std::string tell(const std::string& id, const std::string& command); // one that QEMU answers at once
    static std::string ownedFolder(const std::string& id);               // "" = not a VM this agent made
    static std::optional<Vm> at(const std::string& folder);
    static std::string option(const std::string& value); // inside QEMU's comma-separated options
    static std::string withoutPaths(const std::string& said, const std::string& folder);
    VmPower powerOf(const std::string& folder) const;
    std::string m_bin;
    std::string m_qemuImg;
    Exec m_copy;
    Launch m_launch;
    Ask m_ask;
    Pause m_pause;
};

} // namespace updraft::vm_hosts
