// +--------------------------------------------------------------------------------------------------+
// | File:        TartHost.h                                                                          |
// | Description: On a Mac, creates and runs virtual machines with Tart, telling its own apart by a   |
// |              mark in the folder.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Tart (Apple's Virtualization framework from the command line, on a Mac). A running VM is the `tart run` process
// itself, started apart from the agent so it goes on without it. Tart knows a VM by its name only, so a random mark in
// the VM's own folder tells the one this agent made from another of the same name.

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
#include <vector>

namespace updraft::vm_hosts
{

class UPDRAFT_VM_HOSTS_EXPORT TartHost : public VmHost
{
public:
    // Starts a program and leaves it running, its output in `log`: "" or why it did not start.
    using Launch = std::function<std::string(const std::string& program, const std::vector<std::string>& args,
                                             const std::string& log)>;

    // `home` is Tart's folder; `exec` and `launch` must run Tart with variables(home).
    TartHost(std::string tart, std::string home, Exec exec, Launch launch, Pause pause = &VmHost::sleep)
        : m_tart(std::move(tart)),
          m_home(std::move(home)),
          m_exec(std::move(exec)),
          m_launch(std::move(launch)),
          m_pause(std::move(pause))
    {}

    // As the owner set it up, through its own tools (VmHosts).
    static std::shared_ptr<VmHost> real(const VmSettings& settings, const std::function<bool()>& leave);
    VmCreated create(const VmCreate& c) override;
    std::string start(const std::string& id) override;
    std::string stop(const std::string& id) override;
    std::string suspend(const std::string& id) override;

    std::string resume(const std::string& id) override { return start(id); }

    std::string remove(const std::string& id) override;
    VmPower power(const std::string& id) override;
    VmSource source(const std::string& id) override;
    std::optional<std::vector<VmOther>> others(std::string* why) override;

    std::string snapshotsUnsupported() const override { return "Tart has no snapshot command"; }

    std::string picturesUnsupported() const override { return "Tart has no command for a picture of the screen"; }

    static bool validNetwork(std::string_view network); // shared | host | bridged:<interface>
    static std::string defaultHome();                   // $TART_HOME, else ~/.tart
    // Its folder, and no clearing away of the owner's cached images to make room for a clone.
    static Variables variables(const std::string& home);
    static Launch processLaunch(const std::string& home);
    // Tart counts a disk in units of 1000^3 bytes; rounded up, so the guest gets at least what was asked for.
    static int diskGb(int gib);
    static std::vector<std::string> runArgs(const std::string& name, const std::string& network,
                                            const std::string& bootDisk);

private:
    struct Machine
    {
        std::string name;
        std::string state;
        std::string mac;
    };

    // what `tart run` must be told each time
    struct Settings
    {
        std::string network;
        std::string mac;
        bool bootDisk = false;
    };

    std::string folder(const std::string& name) const;
    std::string ownedName(const std::string& id) const; // "" = not the VM the agent made
    std::optional<std::vector<Machine>> list(std::string* why);
    std::optional<Machine> get(const std::string& name);
    VmSource sizeOf(const std::string& name);
    std::string configure(const VmCreate& c, const std::string& name);
    std::string sourceName(const VmCreate& c) const; // "" = a copy of a VM that is not the agent's
    std::string sourceProblem(const VmCreate& c, const std::vector<Machine>& all) const;
    std::string waitUntilRunning(const std::string& name, const Settings& s, const std::string& log);
    std::string failed(const std::string& what, const base::Process::Outcome& o) const;
    std::string withoutPaths(std::string said) const;
    static std::optional<Settings> settingsFrom(const std::string& json);
    std::string m_tart;
    std::string m_home;
    Exec m_exec;
    Launch m_launch;
    Pause m_pause;
};

} // namespace updraft::vm_hosts
