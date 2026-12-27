// +--------------------------------------------------------------------------------------------------+
// | File:        BootHost.h                                                                          |
// | Description: A machine dnsmasq gives a name to.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/Export.h"

#include <string>

namespace updraft::boot_net
{

// A machine dnsmasq gives a name to.
struct UPDRAFT_BOOT_NET_EXPORT BootHost
{
    std::string mac;      // lower-case aa:bb:cc:dd:ee:ff
    std::string hostname; // one lower-case DNS label
    bool operator==(const BootHost&) const = default;
};

} // namespace updraft::boot_net
