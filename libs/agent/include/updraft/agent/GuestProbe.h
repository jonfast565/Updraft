#pragma once
// Whether this machine is a virtual machine, whose, and whether that hypervisor's guest tools are running. Facts, not
// verdicts: anything the agent cannot tell is "unknown", never "none" or "running".

#include "updraft/agent/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT GuestProbe
{
public:
    struct Facts
    {
        std::string hypervisor = "unknown"; // vmware | qemu | apple | hyperv | virtualbox | none | unknown
        std::string guestTools = "unknown"; // running | absent | unknown (absent with no hypervisor)
    };

    static Facts probe();

    // Linux, from a root folder (/ on the machine, a fake tree in tests): DMI, PCI devices, the CPU's hypervisor flag, /proc.
    static Facts fromRoot(const std::string& root);
    static std::string fromDmi(std::string_view vendor, std::string_view product); // "" when it does not say
    static std::string fromPci(const std::string& root);                           // "" when no device says it
    static std::string fromMacModel(bool vmmPresent, std::string_view model);
    // The guest tools' process for each hypervisor among the running processes' names.
    static std::string toolsFrom(const std::string& hypervisor, const std::vector<std::string>& processes, bool listed);
    static std::string
    windowsService(const std::string& hypervisor); // the guest tools' service on Windows, "" when none is known

private:
    static Facts mac();
    static Facts windows();
};

} // namespace updraft::agent
