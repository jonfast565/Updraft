// +--------------------------------------------------------------------------------------------------+
// | File:        VmFolder.h                                                                          |
// | Description: The folder made for one virtual machine, removed only when the mark inside names    |
// |              that machine.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The folder the agent makes for one VM (libvirt and Hyper-V leave a deleted VM's disks behind). A mark inside names
// the VM it belongs to, and only a folder with the right mark is ever removed.

#include "updraft/agent/Export.h"

#include <string>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT VmFolder
{
public:
    static constexpr const char* kMark = ".updraft-vm";
    static std::string path(const std::string& dir, const std::string& name);
    static std::string file(const std::string& folder, const std::string& name);
    static bool mark(const std::string& folder, const std::string& id);
    static bool owns(const std::string& folder, const std::string& id);
    // "" once it is gone, or why its files stay.
    static std::string remove(const std::string& folder, const std::string& id);
};

} // namespace updraft::agent
