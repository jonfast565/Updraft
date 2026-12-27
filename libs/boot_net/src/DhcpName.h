// +--------------------------------------------------------------------------------------------------+
// | File:        DhcpName.h                                                                          |
// | Description: The word under which a way of handling DHCP is written.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/BootNetwork.h"

#include <cctype>

namespace updraft::boot_net
{

struct DhcpName
{
    using Dhcp = BootNetwork::Dhcp;

    Dhcp dhcp;
    const char* name;
};

} // namespace updraft::boot_net
