// +--------------------------------------------------------------------------------------------------+
// | File:        FirewallRule.h                                                                      |
// | Description: A firewall exception a script asks for, for a program or a port.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <string>

namespace updraft::uds
{

struct UPDRAFT_UDS_RUNTIME_EXPORT FirewallRule
{
    std::string name;
    std::string program; // executable the rule applies to (may be empty when a port is given)
    int port = 0;        // 0 = any port
    std::string proto = "tcp";
};

} // namespace updraft::uds
