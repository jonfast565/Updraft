#pragma once
#include "updraft/boot_net/Export.h"

#include <string>

namespace updraft::boot_net {

// Which dnsmasq to run: where package managers put it, when the owner does not name it. Homebrew's folder belongs to a person, who could put
// anything there: root starts it only when the owner of the machine names it.
class UPDRAFT_BOOT_NET_EXPORT DnsmasqProgram {
public:
    static std::string find(const std::string &named);   // "" when there is none

private:
    static bool runsAsRoot();
};

} // namespace updraft::boot_net
