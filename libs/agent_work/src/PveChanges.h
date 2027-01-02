// +--------------------------------------------------------------------------------------------------+
// | File:        PveChanges.h                                                                        |
// | Description: What proxmox-setup changes on a Proxmox VE server: each command is shown first, and |
// |              with --dry-run only shown.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Role.h"
#include "updraft/vm_hosts/VmHost.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

// What proxmox-setup changes on a Proxmox VE server: each command is shown first, and with --dry-run only shown. All
// answer "" or why not.
class PveChanges
{
public:
    using Log = std::function<void(const std::string& line)>;

    PveChanges(const vm_hosts::VmHost::Exec& exec, const Log& log, bool dryRun)
        : m_exec(exec),
          m_log(log),
          m_dryRun(dryRun)
    {}

    std::string run(const std::string& program, const std::vector<std::string>& args, std::string* output = nullptr);
    std::string role(const Role& role); // made, or given just these rights
    std::string allow(const Role& role, const std::string& path, const std::string& user);

    // Whether `pveum <args>` lists an entry with this value; false with *why when it can't be told.
    bool lists(const std::vector<std::string>& args, const char* key, const std::string& value, std::string* why) const;

private:
    const vm_hosts::VmHost::Exec& m_exec;
    const Log& m_log;
    bool m_dryRun;
};

} // namespace updraft::agent
