// +--------------------------------------------------------------------------------------------------+
// | File:        GuestProbe.h                                                                        |
// | Description: Tells whether this machine is a virtual machine, on which hypervisor, and if its    |
// |              guest tools run.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Whether this machine is a virtual machine, whose, and whether that hypervisor's guest tools are running. Facts, not
// verdicts: anything the agent cannot tell is "unknown", never "none" or "running".

#include "updraft/machine_facts/Export.h"

#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT GuestProbe
{
public:
    struct Facts
    {
        std::string hypervisor = "unknown"; // vmware | qemu | apple | hyperv | virtualbox | none | unknown
        std::string guestTools = "unknown"; // running | absent | unknown (absent with no hypervisor)
    };

    static Facts probe();

    // Linux, from a root folder (/ on the machine, a fake tree in tests): DMI, PCI devices, the CPU's hypervisor flag,
    // /proc.
    static Facts fromRoot(const std::string& root);
    static std::string fromDmi(std::string_view vendor, std::string_view product); // "" when it does not say
    static std::string fromPci(const std::string& root);                           // "" when no device says it
    static std::string fromMacModel(bool vmmPresent, std::string_view model);
    // The guest tools' process for each hypervisor among the running processes' names.
    static std::string toolsFrom(const std::string& hypervisor, const std::vector<std::string>& processes, bool listed);
    static std::string
    windowsService(const std::string& hypervisor); // the guest tools' service on Windows, "" when none is known

private:
    static std::string firstLine(const std::string& path);

    static Facts mac();
    static Facts windows();
};

} // namespace updraft::agent
