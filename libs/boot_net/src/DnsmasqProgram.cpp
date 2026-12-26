#include "updraft/boot_net/DnsmasqProgram.h"

#include "updraft/base/Fs.h"
#include "updraft/base/TrustedPath.h"

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::boot_net {

using base::Fs;

bool DnsmasqProgram::runsAsRoot()
{
#ifdef _WIN32
    return false;
#else
    return ::geteuid() == 0;
#endif
}

std::string DnsmasqProgram::find(const std::string &named)
{
    if (!named.empty()) return Fs::existsAny(named) ? named : std::string();
    for (const char *p : {"/usr/sbin/dnsmasq", "/sbin/dnsmasq", "/usr/local/sbin/dnsmasq", "/opt/homebrew/sbin/dnsmasq"})
        if (Fs::existsAny(p) && (!runsAsRoot() || base::TrustedPath::onlyAdministratorsChange(p))) return p;
    return {};
}

} // namespace updraft::boot_net
