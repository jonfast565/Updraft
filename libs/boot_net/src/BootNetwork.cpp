#include "updraft/boot_net/BootNetwork.h"

#include "updraft/base/NetNames.h"
#include "updraft/boot_net/Ipv4.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace updraft::boot_net
{

using base::Json;
using Dhcp = BootNetwork::Dhcp;

namespace
{

struct DhcpName
{
    Dhcp dhcp;
    const char* name;
};

const DhcpName kDhcp[] =
{
    {
        Dhcp::Dnsmasq,
        "dnsmasq"
    },
    {
        Dhcp::Proxy,
        "proxy"
    },
    {
        Dhcp::None,
        "none"
    }
};

std::string str(const Json& v, const std::string& def = {})
{
    return v.isString() ? v.asString() : def;
}

// The reader of a network, one part per step.
class Reader
{
public:
    Reader(const Json& o, const std::string& prefix, BootNetwork* n, std::string* why)
        : m_o(o),
          m_prefix(prefix),
          m_n(n),
          m_why(why)
    {}

    bool read()
    {
        using Step = bool (Reader::*)();
        static const Step steps[] = { &Reader::place, &Reader::range, &Reader::services, &Reader::ipxe };
        return std::all_of(std::begin(steps), std::end(steps),
                           [this](auto step)
                           {
                               return (this->*step)();
                           });
    }

private:
    bool refuse(const std::string& msg)
    {
        if (m_why)
        {
            *m_why = m_prefix + msg;
        }

        return false;
    }

    bool place()
    {
        m_n->interfaceName = str(m_o["interface"]);
        const auto ok = [](char ch)
        {
            return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '_' || ch == '-';
        };

        const std::string& i = m_n->interfaceName;
        if (i.empty() || i.size() > 15 || !std::all_of(i.begin(), i.end(), ok))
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
        const auto it = std::find_if(std::begin(kDhcp), std::end(kDhcp),
                                     [&](const DhcpName& d)
                                     {
                                         return name == d.name;
                                     });

        if (it == std::end(kDhcp))
        {
            return refuse("dhcp must be dnsmasq, proxy or none");
        }

        m_n->dhcp = it->dhcp;
        return true;
    }

    bool range()
    {
        if (m_n->dhcp != Dhcp::Dnsmasq)
        {
            return true;
        }

        const Json& r = m_o["dhcp_range"];

        if (!r.isArray() || r.size() != 2)
        {
            return refuse("dhcp_range must be [first, last]");
        }

        m_n->rangeFirst = str(r.array()[0]);
        m_n->rangeLast = str(r.array()[1]);
        m_n->router = str(m_o["router"], m_n->address);

        for (const Json& d : m_o["dns"].isArray() ? m_o["dns"].array() : Json::Array{})
        {
            m_n->dns.push_back(str(d));
        }

        if (m_n->dns.empty())
        {
            m_n->dns.push_back(m_n->router);
        }

        return subnet();
    }

    bool subnet()
    {
        const std::uint32_t mask = *Ipv4::parse(m_n->netmask), self = *Ipv4::parse(m_n->address);
        const auto first = Ipv4::parse(m_n->rangeFirst), last = Ipv4::parse(m_n->rangeLast),
                   router = Ipv4::parse(m_n->router);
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

        if (!std::all_of(m_n->dns.begin(), m_n->dns.end(),
                         [](const std::string& d)
                         {
                             return Ipv4::parse(d).has_value();
                         }))
        {
            return refuse("dns must list IPv4 addresses");
        }

        return true;
    }

    bool services()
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

    bool ipxe()
    {
        const Json& x = m_o["ipxe"];
        if (!BootFile::read(x["bios"], &m_n->ipxeBios) || !BootFile::read(x["efi"], &m_n->ipxeEfi) ||
            !BootFile::read(x["arm64"], &m_n->ipxeArm64))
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

    const Json& m_o;
    const std::string& m_prefix;
    BootNetwork* m_n;
    std::string* m_why;
};

} // namespace

bool BootFile::validName(std::string_view name)
{
    const auto ok = [](char c)
    {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' || c == '+';
    };

    return !name.empty() && name.size() <= 255 && name.front() != '.' && std::all_of(name.begin(), name.end(), ok);
}

bool BootFile::read(const Json& o, BootFile* out)
{
    if (o.isNull())
    {
        return true;
    }

    if (!o.isObject())
    {
        return false;
    }

    *out = { str(o["name"]), str(o["sha256"]) };
    return validName(out->name) && base::NetNames::sha256(out->sha256);
}

std::string BootNetwork::baseUrl() const
{
    return "http://" + serveAs + ':' + std::to_string(httpPort);
}

bool BootNetwork::read(const Json& o, const std::string& prefix, BootNetwork* out, std::string* why)
{
    BootNetwork n;

    if (!Reader(o, prefix, &n, why).read())
    {
        return false;
    }

    *out = std::move(n);
    return true;
}

std::vector<std::string> BootNetwork::keys()
{
    return
    {
        "dhcp", "interface", "address", "serve_as", "netmask", "dhcp_range", "router", "dns", "lease_minutes",
        "http_port", "ipxe"
    };
}

Json BootNetwork::toJson() const
{
    Json o = Json::Object(), pins = Json::Object();
    const auto mode = std::find_if(std::begin(kDhcp), std::end(kDhcp),
                                   [this](const DhcpName& d)
                                   {
                                       return d.dhcp == dhcp;
                                   });
    o.set("dhcp", mode->name)
        .set("interface", interfaceName)
        .set("address", address)
        .set("serve_as", serveAs)
        .set("netmask", netmask);

    if (dhcp == Dhcp::Dnsmasq)
    {
        Json servers = Json::Array{};

        for (const std::string& d : dns)
        {
            servers.push(d);
        }

        o.set("dhcp_range", Json::Array{ rangeFirst, rangeLast }).set("router", router).set("dns", std::move(servers));
    }

    o.set("lease_minutes", leaseMinutes).set("http_port", httpPort);

    for (const auto& [key, file] :
         { std::pair{ "bios", &ipxeBios }, std::pair{ "efi", &ipxeEfi }, std::pair{ "arm64", &ipxeArm64 } })
    {
        if (file->empty())
        {
            continue;
        }

        Json pin = Json::Object();
        pins.set(key, pin.set("name", file->name).set("sha256", file->sha256));
    }

    return o.set("ipxe", std::move(pins));
}

} // namespace updraft::boot_net
