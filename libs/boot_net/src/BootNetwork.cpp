#include "updraft/boot_net/BootNetwork.h"

#include "DhcpName.h"
#include "Reader.h"
#include "updraft/base/NetNames.h"
#include "updraft/boot_net/Ipv4.h"

#include <algorithm>
#include <cctype>
#include <iterator>

namespace updraft::boot_net
{

using base::Json;

std::string BootNetwork::baseUrl() const
{
    return "http://" + serveAs + ':' + std::to_string(httpPort);
}

bool BootNetwork::read(const Json& o, const std::string& prefix, BootNetwork* out, std::string* why)
{
    BootNetwork network;

    if (!Reader(o, prefix, &network, why).read())
    {
        return false;
    }

    *out = std::move(network);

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
    Json object = Json::Object();
    Json pins = Json::Object();

    const auto hasDhcp = [this](const DhcpName& d)
    {
        return d.dhcp == dhcp;
    };

    const auto mode = std::find_if(std::begin(Reader::kDhcp), std::end(Reader::kDhcp), hasDhcp);

    object.set("dhcp", mode->name)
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

        object.set("dhcp_range", Json::Array{ rangeFirst, rangeLast })
            .set("router", router)
            .set("dns", std::move(servers));
    }

    object.set("lease_minutes", leaseMinutes).set("http_port", httpPort);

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

    return object.set("ipxe", std::move(pins));
}

} // namespace updraft::boot_net
