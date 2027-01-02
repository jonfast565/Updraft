#include "NewBridge.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/boot_net/Ipv4.h"

namespace updraft::agent
{

using base::Fs;
using base::Text;

std::string NewBridge::check(const ProxmoxSetup::Subnet& net, const std::string& natOut,
                             const vm_hosts::VmHost::Exec& exec) const
{
    if (Fs::existsAny(m_interfaces + ".new"))
    {
        return "network changes made in Proxmox's page wait to be applied: apply or drop them first";
    }

    const auto text = Fs::readFile(m_interfaces, 1 << 20);

    if (!text)
    {
        return "cannot read " + m_interfaces;
    }

    if (Text::contains(*text, "iface " + m_name + " "))
    {
        return m_name + " is in " + m_interfaces + " but not up: bring it up first (ifup " + m_name + ")";
    }

    if (!natOut.empty() && !Fs::existsAny(m_sysNet + "/" + natOut))
    {
        return "there is no bridge " + natOut;
    }

    const auto routes = exec("ip", { "-o", "-4", "route", "show", "table", "main" });

    if (!routes.ok())
    {
        return vm_hosts::VmHost::failure("ip", routes);
    }

    for (const std::string& line : Text::split(routes.output, '\n'))
    {
        const std::string to = line.substr(0, line.find(' '));
        const std::size_t slash = to.find('/');
        const auto to4 = boot_net::Ipv4::parse(to.substr(0, slash));
        std::int64_t bits = 32;

        if (!to4 || (slash != std::string::npos && !Text::toInt64(to.substr(slash + 1), &bits)) || bits < 1 ||
            bits > 32)
        {
            continue;
        }

        const std::uint32_t common = net.mask & (~std::uint32_t(0) << (32 - bits));
        if ((*to4 & common) == (net.address & common))
        {
            return net.text + " is in use here already (" + to + ")";
        }
    }

    return {};
}

std::string NewBridge::add(const std::string& stanza, PveChanges changes, bool dryRun) const
{
    const auto text = Fs::readFile(m_interfaces, 1 << 20);

    if (!text)
    {
        return "cannot read " + m_interfaces;
    }

    std::string why;

    if (!dryRun && (!Fs::writeFileAtomic(m_interfaces + ".before-updraft", *text, Fs::Access::KeepOrShared, &why) ||
                    !Fs::writeFileAtomic(m_interfaces, *text + stanza, Fs::Access::KeepOrShared, &why)))
    {
        return "cannot write " + m_interfaces + ": " + why;
    }

    why = changes.run("ifup", { m_name });

    if (!why.empty())
    {
        Fs::writeFileAtomic(m_interfaces, *text, Fs::Access::KeepOrShared);
    }

    return why;
}

} // namespace updraft::agent
