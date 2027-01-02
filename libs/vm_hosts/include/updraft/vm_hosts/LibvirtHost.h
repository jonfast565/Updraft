// +--------------------------------------------------------------------------------------------------+
// | File:        LibvirtHost.h                                                                       |
// | Description: On Linux, creates and runs QEMU/KVM virtual machines through libvirt's per-user     |
// |              session.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/Export.h"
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
#include <string>
#include <string_view>
#include <vector>

// QEMU/KVM on Linux through libvirt's per-user session (qemu:///session, no root). virsh is told what to do in separate
// arguments, and a VM is described in XML written with an XML library, so no value can add an element of its own.

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT LibvirtHost : public VmHost
{
public:
    // `slow` runs what copies whole disks or saves memory; empty = `exec`. Both must run the tools with LC_ALL=C: their
    // words are read.
    LibvirtHost(std::string virsh, std::string qemuImg, Exec exec, Exec slow = {})
        : m_virsh(std::move(virsh)),
          m_qemuImg(std::move(qemuImg)),
          m_exec(std::move(exec)),
          m_slow(slow ? std::move(slow) : m_exec)
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    VmCreated create(const VmCreate& c) override;

    std::string diskFormat() const override { return "qcow2"; }

    std::string start(const std::string& uuid) override;
    std::string stop(const std::string& uuid) override;

    std::string shutdownUnsupported() const override { return {}; }

    std::string shutDown(const std::string& uuid) override;

    std::string resetUnsupported() const override { return {}; }

    std::string reset(const std::string& uuid) override;
    std::string suspend(const std::string& uuid) override;
    std::string resume(const std::string& uuid) override;
    std::string remove(const std::string& uuid) override;
    VmPower power(const std::string& uuid) override;

    std::string snapshotsUnsupported() const override { return {}; }

    std::optional<VmSpace> space(const std::string& uuid) override;
    VmSource source(const std::string& uuid) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;
    std::optional<std::vector<std::string>> snapshots(const std::string& uuid, std::string* why) override;
    std::string takeSnapshot(const std::string& uuid, const std::string& name) override;
    std::string revertTo(const std::string& uuid, const std::string& name) override;
    std::string deleteSnapshot(const std::string& uuid, const std::string& name) override;

    std::string picturesUnsupported() const override { return {}; }

    std::string picture(const std::string& uuid, const std::string& file) override;

    static constexpr const char* kUri = "qemu:///session";
    static std::string newUuid();
    static bool validNetwork(std::string_view network); // user | bridge:<interface>

private:
    base::Process::Outcome virsh(std::vector<std::string> args);
    std::string simple(const std::string& verb, const std::string& uuid);
    std::string makeDisks(const VmCreate& c, const std::string& folder, std::string* xml, const std::string& uuid);
    void snapshotVariables(const std::string& uuid, const std::string& folder);
    std::string copyVariables(const std::string& templateXml, const std::string& folder, std::string* xml);
    std::string cloneDisk(const VmCreate& c, const std::string& disk, std::string* templateXml);
    std::string m_virsh;
    std::string m_qemuImg;
    Exec m_exec;
    Exec m_slow;
};

} // namespace updraft::vm_hosts
