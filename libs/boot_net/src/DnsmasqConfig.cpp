#include "updraft/boot_net/DnsmasqConfig.h"

#include "updraft/boot_net/DhcpLease.h"

#include "updraft/base/NetNames.h"
#include "updraft/boot_net/Ipv4.h"

#include <algorithm>

namespace updraft::boot_net
{

// Beside the network's own DHCP server: only answers to PXE clients, about where to boot from. A proxy names the first
// file as a PXE service, by the client's architecture; iPXE takes the plain boot file.
std::string DnsmasqConfig::proxy(const BootNetwork& c)
{
    const std::uint32_t mask = Ipv4::parse(c.netmask).value_or(0);
    std::string out =
        "dhcp-range=" + Ipv4::text(Ipv4::parse(c.address).value_or(0) & mask) + ",proxy," + c.netmask + "\n";

    const auto service = [&](const char* arch, const char* file)
    {
        out += std::string("pxe-service=tag:!ipxe,") + arch + ",Updraft," + file + "\n";
    };

    if (!c.ipxeBios.empty())
    {
        service("x86PC", "undionly.kpxe");
    }

    out += "pxe-service=tag:ipxe,x86PC,Updraft," + c.baseUrl() +
           "/pxe.ipxe\n"; // on BIOS a proxy sends iPXE no plain boot file

    for (const char* arch : { "BC_EFI", "X86-64_EFI" })
    {
        if (!c.ipxeEfi.empty())
        {
            service(arch, "ipxe.efi");
        }
    }

    if (!c.ipxeArm64.empty())
    {
        service("ARM64_EFI", "ipxe-arm64.efi");
    }

    return out;
}

std::string DnsmasqConfig::addresses(const BootNetwork& c, const Paths& p)
{
    std::string dns;
    std::string out;

    for (const std::string& d : c.dns)
    {
        dns += (dns.empty() ? "" : ",") + d;
    }

    out += "dhcp-range=" + c.rangeFirst + ',' + c.rangeLast + ',' + c.netmask + ',' + std::to_string(c.leaseMinutes) +
           "m\n";
    out += "dhcp-option=option:router," + c.router + "\ndhcp-option=option:dns-server," + dns + "\n";
    out += "dhcp-authoritative\n";
    out += "dhcp-hostsfile=" + p.hostsFile + "\n";
    out += "dhcp-match=set:efi64,option:client-arch,7\ndhcp-match=set:efi64,option:client-arch,9\n";
    out += "dhcp-match=set:arm64,option:client-arch,11\n";

    if (!c.ipxeBios.empty())
    {
        out += "dhcp-boot=tag:!ipxe,tag:!efi64,tag:!arm64,undionly.kpxe\n";
    }

    if (!c.ipxeEfi.empty())
    {
        out += "dhcp-boot=tag:!ipxe,tag:efi64,ipxe.efi\n";
    }

    if (!c.ipxeArm64.empty())
    {
        out += "dhcp-boot=tag:!ipxe,tag:arm64,ipxe-arm64.efi\n";
    }

    return out;
}

std::string DnsmasqConfig::text(const BootNetwork& c, const Paths& p)
{
    std::string out = "# written by updraftd for the boot server role; changes here are replaced\n";
    out += "port=0\n"; // no DNS service
    out += "interface=" + c.interfaceName + "\nbind-interfaces\n";
    out += "pid-file=" + p.pidFile + "\nenable-tftp\ntftp-root=" + p.tftpRoot + "\n";

    // Beside a router it gives out nothing, but opens the file all the same, as root: without this, one in a folder of
    // Homebrew's.
    out += "dhcp-leasefile=" + p.leaseFile + "\n";
    out += "dhcp-userclass=set:ipxe,iPXE\n";
    out += c.dhcp == BootNetwork::Dhcp::Proxy ? proxy(c) : addresses(c, p);
    out += "dhcp-boot=tag:ipxe," + c.baseUrl() + "/pxe.ipxe\n";
    out += "log-facility=-\n";

    return out;
}

std::string DnsmasqConfig::hosts(const std::vector<BootHost>& hosts)
{
    std::string out;

    for (const BootHost& h : hosts)
    {
        out += h.mac + ',' + h.hostname + '\n';
    }

    return out;
}

std::optional<DhcpLease> DnsmasqConfig::leaseFromLog(std::string_view line)
{
    const std::size_t at = line.find("DHCPACK(");

    if (at == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::size_t close = line.find(')', at);

    if (close == std::string_view::npos)
    {
        return std::nullopt;
    }

    std::vector<std::string> words;

    std::string rest(line.substr(close + 1));
    for (std::size_t i = 0; i < rest.size();)
    {
        const std::size_t result = rest.find_first_not_of(" \t\r\n", i);

        if (result == std::string::npos)
        {
            break;
        }

        const std::size_t least = std::min(rest.find_first_of(" \t\r\n", result), rest.size());

        words.push_back(rest.substr(result, least - result));
        i = least;
    }

    if (words.size() < 2 || !Ipv4::parse(words[0]) || !base::NetNames::mac(words[1]))
    {
        return std::nullopt;
    }

    return DhcpLease
    {
        words[1], words[0], words.size() > 2 && base::NetNames::host(words[2]) ? words[2] : std::string()
    };
}

} // namespace updraft::boot_net
