// +--------------------------------------------------------------------------------------------------+
// | File:        ProxmoxSetupCommand.h                                                               |
// | Description: updraftd proxmox-setup ...: takes the arguments after "proxmox-setup".              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/ProxmoxSetup.h"
#include "updraft/base/CommandLine.h"

#include <string>
#include <vector>

// updraftd proxmox-setup ...: takes the arguments after "proxmox-setup".
class ProxmoxSetupCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static updraft::base::CommandLine options();
    static bool isRoot();
    static updraft::agent::ProxmoxSetup::Options from(const updraft::base::CommandLine& c);
    static int fail(const std::string& why);
};
