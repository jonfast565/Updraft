// +--------------------------------------------------------------------------------------------------+
// | File:        HyperVHost.h                                                                        |
// | Description: Windows: creates and runs Hyper-V virtual machines with fixed PowerShell scripts.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Hyper-V on Windows, through its PowerShell module. The scripts are fixed; every value reaches them in an environment
// variable (UPDRAFT_VM_...), never as script text. The agent's user must be in the Hyper-V Administrators group.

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
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT HyperVHost : public VmHost
{
public:
    using Values = std::vector<std::pair<std::string, std::string>>; // NAME (without the prefix) -> value
    using Run = std::function<base::Process::Outcome(const std::string& script, const Values& values)>;

    explicit HyperVHost(Run run)
        : m_run(std::move(run))
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    VmCreated create(const VmCreate& c) override;

    std::string imageRefusal(const VmSettings::Image& image) const override;
    std::string start(const std::string& id) override;
    std::string stop(const std::string& id) override;

    std::string shutdownUnsupported() const override { return {}; }

    std::string shutDown(const std::string& id) override;

    std::string resetUnsupported() const override { return {}; }

    std::string reset(const std::string& id) override;
    std::string suspend(const std::string& id) override;
    std::string resume(const std::string& id) override;
    std::string remove(const std::string& id) override;
    std::string snapshotsUnsupported() const override;
    VmPower power(const std::string& id) override;
    VmSource source(const std::string& id) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;

    static const char* const kCreate;
    static const char* const kStart;
    static const char* const kStop;
    static const char* const kShutDown;
    static const char* const kReset;
    static const char* const kSuspend;
    static const char* const kDelete;
    static const char* const kPower;
    static const char* const kLook;
    static const char* const kList;
    static constexpr const char* kPrefix = "UPDRAFT_VM_";
    static Run powerShell(const std::string& program); // runs a script with the values in its environment
    static bool validSwitch(std::string_view name);    // 1 to 64 printable characters, no wildcards

private:
    static std::string said(const base::Process::Outcome& o, std::string_view key);
    static std::string nativePath(const std::string& path);
    static std::string withColons(const std::string& mac);

    std::string simple(const char* script, const std::string& id, const std::string& what);
    Run m_run;
};

} // namespace updraft::vm_hosts
