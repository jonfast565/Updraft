// +--------------------------------------------------------------------------------------------------+
// | File:        UtmHost.h                                                                           |
// | Description: On a Mac, creates and runs UTM virtual machines through fixed AppleScripts.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/fleet/Vms.h"
#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmOther.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSettings.h"
#include "updraft/vm_hosts/VmSource.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT UtmHost : public VmHost
{
public:
    // `copy` runs what copies whole disks; empty = `exec`.
    explicit UtmHost(Exec exec, std::string osascript = "/usr/bin/osascript", Exec copy = {})
        : m_exec(std::move(exec)),
          m_copy(copy ? std::move(copy) : m_exec),
          m_osascript(std::move(osascript))
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    static bool validNetwork(std::string_view network); // shared | host | bridged:<interface>
    VmCreated create(const VmCreate& c) override;

    bool savedLooksStopped() const override { return true; } // of one it saved to disk

    std::string diskFormat() const override { return "qcow2"; }

    std::string start(const std::string& id) override;
    std::string stop(const std::string& id) override;

    std::string shutdownUnsupported() const override { return {}; }

    std::string shutDown(const std::string& id) override;
    std::string suspend(const std::string& id) override;
    std::string resume(const std::string& id) override;
    std::string remove(const std::string& id) override;
    std::string snapshotsUnsupported() const override;
    VmPower power(const std::string& id) override;
    VmSource source(const std::string& id) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;

    static const char* const kLook;
    static const char* const kList;
    static const char* const kCreate;
    static const char* const kClone;
    static const char* const kStart;
    static const char* const kStop;
    static const char* const kShutDown;
    static const char* const kSuspend;
    static const char* const kDelete;
    // osascript's arguments: -e <line> for each line of a fixed script, then the values.
    static std::vector<std::string> scriptArgs(const char* script, const std::vector<std::string>& values);
    static std::vector<std::string> createValues(const VmCreate& c);
    static std::pair<std::string, std::string> networkValues(const VmSettings::Network& n); // mode, bridge interface

private:
    VmCreated created(const base::Process::Outcome& o, const std::string& what) const;
    std::string simple(const char* script, const std::string& id, const std::string& what);
    Exec m_exec;
    Exec m_copy;
    std::string m_osascript;
};

} // namespace updraft::vm_hosts
