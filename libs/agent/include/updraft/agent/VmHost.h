#pragma once
// The hypervisors a vm command drives, behind one interface: VMware Fusion (vmcli and vmrun) and UTM (AppleScript run
// by osascript; utmctl cannot set a MAC). Every value reaches them as a separate argument: never through a shell, and
// for UTM never inside the script text (the scripts are fixed and read their values from `on run argv`).

#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/base/Process.h"
#include "updraft/fleet/Vms.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent {

struct UPDRAFT_AGENT_EXPORT VmCreate {
    fleet::VmEntry entry;
    std::string dir;                        // the owner's folder for new VMs
    std::string templateRef;                // the owner's template (.vmx path or UTM VM name), when entry has one
    std::string bootDisk;                   // a raw FAT image (BootDisk) to attach as a second disk; "" = none
    AgentConfig::Vms::Network network;
};

struct UPDRAFT_AGENT_EXPORT VmCreated {
    std::string id;      // what the agent keeps to find it again: the .vmx path, or UTM's VM id
    std::string mac;     // as the hypervisor reports it after creating
    std::string code;    // "" | tool | automation | exists
    std::string error;
};

class UPDRAFT_AGENT_EXPORT VmHost {
public:
    using Exec = std::function<base::Process::Outcome(const std::string &program, const std::vector<std::string> &args)>;
    virtual ~VmHost() = default;
    virtual VmCreated create(const VmCreate &c) = 0;
    // "" or why not, for a VM this agent created
    virtual std::string start(const std::string &id) = 0;
    virtual std::string stop(const std::string &id) = 0;
    virtual std::string remove(const std::string &id) = 0;
    static Exec processExec(int timeoutMs = 5 * 60 * 1000);
    static std::string failure(const std::string &what, const base::Process::Outcome &o);   // the tool's own words
};

class UPDRAFT_AGENT_EXPORT FusionHost : public VmHost {
public:
    FusionHost(std::string vmcli, std::string vmrun, Exec exec) : m_vmcli(std::move(vmcli)), m_vmrun(std::move(vmrun)), m_exec(std::move(exec)) {}
    VmCreated create(const VmCreate &c) override;
    std::string start(const std::string &vmx) override;
    std::string stop(const std::string &vmx) override;
    std::string remove(const std::string &vmx) override;

    static std::string guestType(const fleet::VmSpec &s);               // arm-debian12-64, ubuntu-64, ...
    static std::string vmxPath(const std::string &dir, const std::string &name);   // <dir>/<name>.vmwarevm/<name>.vmx
    // The .vmx entries a new VM gets (the disk and boot disk only for a spec), in order.
    static std::vector<std::pair<std::string, std::string>> entries(const VmCreate &c, bool fromSpec);
    // A VMware descriptor that makes a raw image an attachable disk (monolithicFlat).
    static std::string flatDescriptor(const std::string &imageFile, std::int64_t bytes);
    static std::string macFrom(const std::string &vmxText);

private:
    std::string set(const std::string &vmx, const std::string &key, const std::string &value);
    std::string attachBootDisk(const std::string &vmx, const std::string &image);
    std::string m_vmcli, m_vmrun;
    Exec m_exec;
};

class UPDRAFT_AGENT_EXPORT UtmHost : public VmHost {
public:
    explicit UtmHost(Exec exec, std::string osascript = "/usr/bin/osascript") : m_exec(std::move(exec)), m_osascript(std::move(osascript)) {}
    VmCreated create(const VmCreate &c) override;
    std::string start(const std::string &id) override;
    std::string stop(const std::string &id) override;
    std::string remove(const std::string &id) override;

    static const char *const kCreate;
    static const char *const kClone;
    static const char *const kStart;
    static const char *const kStop;
    static const char *const kDelete;
    // osascript's arguments: -e <line> for each line of a fixed script, then the values.
    static std::vector<std::string> scriptArgs(const char *script, const std::vector<std::string> &values);
    static std::vector<std::string> createValues(const VmCreate &c);
    static std::pair<std::string, std::string> networkValues(const AgentConfig::Vms::Network &n);   // mode, bridge interface

private:
    VmCreated created(const base::Process::Outcome &o, const std::string &what) const;
    std::string simple(const char *script, const std::string &id, const std::string &what);
    Exec m_exec;
    std::string m_osascript;
};

} // namespace updraft::agent
