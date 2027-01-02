// +--------------------------------------------------------------------------------------------------+
// | File:        VirtualBoxHost.h                                                                    |
// | Description: Creates and runs VirtualBox virtual machines with VBoxManage.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// VirtualBox through VBoxManage, on macOS, Windows and Linux. Every value is an argument of its own, and what a VM is
// and does is read from `showvminfo --machinereadable`. A VM is known by the UUID the agent gives it, its files by the
// mark in its folder.

#include "updraft/vm_hosts/Export.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmOther.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSettings.h"
#include "updraft/vm_hosts/VmSource.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT VirtualBoxHost : public VmHost
{
public:
    // `slow` runs what copies whole disks; empty = `exec`. Both must run the tool with LC_ALL=C.
    VirtualBoxHost(std::string tool, Exec exec, Exec slow = {}, Pause pause = &VmHost::sleep)
        : m_tool(std::move(tool)),
          m_exec(std::move(exec)),
          m_slow(slow ? std::move(slow) : m_exec),
          m_pause(std::move(pause))
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    VmCreated create(const VmCreate& c) override;

    std::string diskFormat() const override { return "vdi"; }

    std::string start(const std::string& uuid) override;
    std::string stop(const std::string& uuid) override;

    std::string shutdownUnsupported() const override { return {}; }

    std::string shutDown(const std::string& uuid) override;

    std::string resetUnsupported() const override { return {}; }

    std::string reset(const std::string& uuid) override;
    std::string suspend(const std::string& uuid) override;

    std::string resume(const std::string& uuid) override { return start(uuid); }

    std::string remove(const std::string& uuid) override;
    VmPower power(const std::string& uuid) override;
    VmSource source(const std::string& uuid) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;

    std::string snapshotsUnsupported() const override { return "snapshots on VirtualBox have not been tried yet"; }

    std::string picturesUnsupported() const override { return {}; }

    std::string picture(const std::string& uuid, const std::string& file) override;

    using Info = std::map<std::string, std::string>;
    // key="value" and key=value lines; a name or value with a quote or a backslash in it is escaped with a backslash.
    static Info infoFrom(const std::string& machineReadable);
    static VmPower powerFrom(const std::string& state);
    static std::string
    macFrom(const std::string& twelveDigits);           // "0800271234AB" -> "08:00:27:12:34:ab"; "" for anything else
    static bool validNetwork(std::string_view network); // nat | <kind>:<name>
    static std::vector<std::string> networkArgs(const std::string& network, const std::string& mac);
    static std::int64_t mebibytes(const std::string& mediumInfo,
                                  std::string_view key); // "Capacity:  4096 MBytes"; -1 = not said
    static std::string osType(const fleet::VmSpec& s);
    static std::string defaultTool();
    // A disk the VM uses from outside its own folder; deleting the VM would delete it too. "" = none.
    static std::string foreignDisk(const Info& info, const std::string& folder);

private:
    static std::string value(const VirtualBoxHost::Info& info, const std::string& key);
    static std::string token(const std::string& line, std::size_t* at, char end);

    std::optional<Info> info(const std::string& vm, std::string* why = nullptr);
    std::string call(const Exec& exec, const std::vector<std::string>& args, const std::string& folder = {});
    std::string attachBootDisk(const std::string& image, const std::string& uuid, const std::string& folder);
    std::string dropSharedFolders(const std::string& uuid, const std::string& folder);
    std::string fromTemplate(const VmCreate& c, const std::string& uuid, const std::string& folder);
    static std::vector<std::string> cardArgs(const VmCreate& c);
    static std::vector<std::string> hardwareArgs(const VmCreate& c, const std::string& uuid);
    std::string fromSpec(const VmCreate& c, const std::string& uuid, const std::string& folder);
    std::string detachBootDisk(const std::string& uuid, const std::string& folder);
    std::string addDisks(const VmCreate& c, const std::string& uuid, const std::string& folder);
    std::string onceUnlocked(const std::vector<std::string>& args, const std::string& folder = {});
    std::string m_tool;
    Exec m_exec;
    Exec m_slow;
    Pause m_pause;
};

} // namespace updraft::vm_hosts
