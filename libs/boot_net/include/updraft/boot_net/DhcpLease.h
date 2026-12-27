// +--------------------------------------------------------------------------------------------------+
// | File:        DhcpLease.h                                                                         |
// | Description: A line of dnsmasq's log about a lease it handed out.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/Export.h"

#include <string>

namespace updraft::boot_net
{

// A line of dnsmasq's log about a lease it handed out.
struct UPDRAFT_BOOT_NET_EXPORT DhcpLease
{
    std::string mac;
    std::string address;
    std::string hostname;
};

} // namespace updraft::boot_net
