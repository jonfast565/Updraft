#pragma once
#include "updraft/boot_net/BootNetwork.h"
#include "updraft/boot_net/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::boot_net
{

// A line of dnsmasq's log about a lease it handed out.
struct UPDRAFT_BOOT_NET_EXPORT DhcpLease
{
    std::string mac, address, hostname;
};

// The text files dnsmasq reads, and its log, as pure functions.
class UPDRAFT_BOOT_NET_EXPORT DnsmasqConfig
{
public:
    struct Paths
    {
        std::string hostsFile, tftpRoot, leaseFile, pidFile;
    };

    static std::string text(const BootNetwork& n, const Paths& p);
    static std::string hosts(const std::vector<BootHost>& hosts); // "mac,hostname" per line
    static std::optional<DhcpLease> leaseFromLog(std::string_view line);

private:
    static std::string proxy(const BootNetwork& n);
    static std::string addresses(const BootNetwork& n, const Paths& p);
};

} // namespace updraft::boot_net
