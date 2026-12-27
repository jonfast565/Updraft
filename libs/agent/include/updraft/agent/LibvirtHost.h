#pragma once
// QEMU/KVM on Linux through libvirt's per-user session (qemu:///session, no root). virsh is told what to do in separate
// arguments, and a VM is described in XML written with an XML library, so no value can add an element of its own.

#include "updraft/agent/Export.h"
#include "updraft/agent/VmHost.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT LibvirtHost : public VmHost
{
public:
    // `slow` runs what copies whole disks or saves memory; empty = `exec`. Both must run the tools with LC_ALL=C: their words are read.
    LibvirtHost(std::string virsh, std::string qemuImg, Exec exec, Exec slow = {})
        : m_virsh(std::move(virsh)),
          m_qemuImg(std::move(qemuImg)),
          m_exec(std::move(exec)),
          m_slow(slow ? std::move(slow) : m_exec)
    {}

    VmCreated create(const VmCreate& c) override;

    std::string diskFormat() const override { return "qcow2"; }

    std::string start(const std::string& uuid) override;
    std::string stop(const std::string& uuid) override;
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
    std::string m_virsh, m_qemuImg;
    Exec m_exec, m_slow;
};

// The XML a VM is defined with.
class UPDRAFT_AGENT_EXPORT LibvirtXml
{
public:
    struct Vm
    {
        std::string uuid, disk, bootDisk; // absolute paths; bootDisk "" = none
        bool kvm = true;                  // false: emulated, for another architecture or a host without KVM
    };

    static std::string domain(const VmCreate& c, const Vm& vm);
    // The template's own description with another name, id, MAC, network and disk. "" and *why for one that cannot be cloned.
    static std::string clone(const std::string& templateXml, const VmCreate& c, const Vm& vm, std::string* why);

    struct Store
    {
        std::string file, format;
    }; // a hard disk or the UEFI boot variables

    static std::vector<Store> stores(const std::string& xml);

    struct Variables
    {
        std::string file, format;
    }; // what libvirt makes new boot variables from; "" = none

    static Variables variables(const std::string& xml);
    static std::string withVariables(const std::string& xml, const std::string& file); // kept in this qcow2 file
    static std::int64_t memoryBytes(const std::string& xml);                           // 0 = not said
    static std::string mac(const std::string& xml); // the first interface's, lower case; "" when there is none
    static std::vector<std::string> files(const std::string& xml); // of its hard disks, "" for one that is not a file
    static bool isBootDisk(const std::string& file);               // the iPXE boot disk this agent gave a VM
    static std::string withOwnVariables(const std::string& xml,
                                        const std::string& file); // these, not new ones from libvirt's template
    // The one hard disk's file, a boot disk of the agent's aside; "" and *why when there is none, or more than one, or it is not a file.
    static std::string disk(const std::string& xml, std::string* why);
};

} // namespace updraft::agent
