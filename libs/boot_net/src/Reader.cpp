#include "Reader.h"

#include "DhcpName.h"
#include "updraft/boot_net/BootFile.h"
#include "updraft/boot_net/Ipv4.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace updraft::boot_net
{

bool Reader::read()
{
    using Step = bool (Reader::*)();
    static const Step steps[] = { &Reader::place, &Reader::range, &Reader::services, &Reader::ipxe };

    const auto matches = [this](auto step)
    {
        return (this->*step)();
    };

    return std::all_of(std::begin(steps), std::end(steps), matches);
}

bool Reader::place()
{
    m_n->interfaceName = str(m_o["interface"]);

    const auto ok = [](char ch)
    {
        return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-';
    };

    const std::string& interfaceName = m_n->interfaceName;
    if (interfaceName.empty() || interfaceName.size() > 15 || !std::ranges::all_of(interfaceName, ok))
    {
        return refuse("interface must name the lab network's interface");
    }

    m_n->address = str(m_o["address"]);
    m_n->netmask = str(m_o["netmask"], m_n->netmask);

    const auto mask = Ipv4::parse(m_n->netmask);
    if (!mask || !Ipv4::isNetmask(*mask) || *mask == 0)
    {
        return refuse("netmask must be a netmask such as 255.255.255.0");
    }

    if (!Ipv4::parse(m_n->address))
    {
        return refuse("address must be this host's IPv4 address on the lab network");
    }

    m_n->serveAs = str(m_o["serve_as"], m_n->address);

    if (!Ipv4::parse(m_n->serveAs))
    {
        return refuse("serve_as must be an IPv4 address");
    }

    const std::string name = str(m_o["dhcp"], "dnsmasq");

    const auto matches = [&](const DhcpName& d)
    {
        return name == d.name;
    };

    const auto it = std::find_if(std::begin(kDhcp), std::end(kDhcp), matches);

    if (it == std::end(kDhcp))
    {
        return refuse("dhcp must be dnsmasq, proxy or none");
    }

    m_n->dhcp = it->dhcp;
    return true;
}

bool Reader::range()
{
    if (m_n->dhcp != Dhcp::Dnsmasq)
    {
        return true;
    }

    const base::Json& dhcpRange = m_o["dhcp_range"];

    if (!dhcpRange.isArray() || dhcpRange.size() != 2)
    {
        return refuse("dhcp_range must be [first, last]");
    }

    m_n->rangeFirst = str(dhcpRange.array()[0]);
    m_n->rangeLast = str(dhcpRange.array()[1]);
    m_n->router = str(m_o["router"], m_n->address);

    for (const base::Json& d : m_o["dns"].isArray() ? m_o["dns"].array() : base::Json::Array{})
    {
        m_n->dns.push_back(str(d));
    }

    if (m_n->dns.empty())
    {
        m_n->dns.push_back(m_n->router);
    }

    return subnet();
}

bool Reader::subnet()
{
    const std::uint32_t mask = *Ipv4::parse(m_n->netmask);
    const std::uint32_t self = *Ipv4::parse(m_n->address);
    const auto first = Ipv4::parse(m_n->rangeFirst);
    const auto last = Ipv4::parse(m_n->rangeLast);
    const auto router = Ipv4::parse(m_n->router);

    const auto inside = [&](std::optional<std::uint32_t> a)
    {
        return a && (*a & mask) == (self & mask);
    };

    if (!inside(first) || !inside(last) || *first > *last)
    {
        return refuse("dhcp_range must be two addresses in " + m_prefix + "address's subnet, in order");
    }

    if (self >= *first && self <= *last)
    {
        return refuse("dhcp_range must not include " + m_prefix + "address");
    }

    if (!inside(router))
    {
        return refuse("router must be in " + m_prefix + "address's subnet");
    }

    const auto matches = [](const std::string& d)
    {
        return Ipv4::parse(d).has_value();
    };

    if (!std::ranges::all_of(m_n->dns, matches))
    {
        return refuse("dns must list IPv4 addresses");
    }

    return true;
}

bool Reader::services()
{
    m_n->leaseMinutes =
        m_o["lease_minutes"].isNumber() ? int(m_o["lease_minutes"].integer().value_or(0)) : m_n->leaseMinutes;
    m_n->httpPort = m_o["http_port"].isNumber() ? int(m_o["http_port"].integer().value_or(0)) : m_n->httpPort;

    if (m_n->leaseMinutes < 2 || m_n->leaseMinutes > 24 * 60)
    {
        return refuse("lease_minutes must be 2 to 1440");
    }

    if (m_n->httpPort < 1 || m_n->httpPort > 65535)
    {
        return refuse("http_port must be a port number");
    }

    return true;
}

bool Reader::ipxe()
{
    const base::Json& ipxe = m_o["ipxe"];
    if (!BootFile::read(ipxe["bios"], &m_n->ipxeBios) || !BootFile::read(ipxe["efi"], &m_n->ipxeEfi) ||
        !BootFile::read(ipxe["arm64"], &m_n->ipxeArm64))
    {
        return refuse("ipxe.bios, .efi and .arm64 must be {name, sha256} of files in the downloads folder");
    }

    const bool pinned = !m_n->ipxeBios.empty() || !m_n->ipxeEfi.empty() || !m_n->ipxeArm64.empty();
    if (m_n->dhcp != Dhcp::None && !pinned)
    {
        return refuse("ipxe must pin bios (undionly.kpxe), efi and/or arm64 (ipxe.efi) for dnsmasq to hand out");
    }

    return true;
}

} // namespace updraft::boot_net
