#include "updraft/boot_net/HelperWire.h"

#include "updraft/base/NetNames.h"
#include "updraft/boot_net/Ipv4.h"

#include <set>

namespace updraft::boot_net
{

using base::Json;

namespace
{

bool refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

} // namespace

Json HelperWire::hosts(const std::vector<BootHost>& hosts)
{
    Json list = Json::Array{}, o = Json::Object();

    for (const BootHost& h : hosts)
    {
        Json one = Json::Object();
        list.push(one.set("mac", h.mac).set("hostname", h.hostname));
    }

    return o.set("hosts", std::move(list));
}

bool HelperWire::readHosts(const Json& params, std::vector<BootHost>* out, std::string* why)
{
    const Json& list = params["hosts"];

    if (!params.isObject() || params.object().size() != 1 || !list.isArray())
    {
        return refuse(why, "serve takes hosts and nothing else");
    }

    if (list.size() > kMaxHosts)
    {
        return refuse(why, "at most " + std::to_string(kMaxHosts) + " hosts");
    }

    std::vector<BootHost> all;

    std::set<std::string> seen;
    for (const Json& h : list.array())
    {
        if (!h.isObject() || h.object().size() != 2 || !h["mac"].isString() || !h["hostname"].isString())
        {
            return refuse(why, "a host has a mac and a hostname");
        }

        BootHost one{ h["mac"].asString(), h["hostname"].asString() };

        if (!base::NetNames::mac(one.mac) || !base::NetNames::host(one.hostname))
        {
            return refuse(why, "a host's mac or hostname is not valid");
        }

        if (!seen.insert(one.mac).second)
        {
            return refuse(why, "a mac is there twice");
        }

        all.push_back(std::move(one));
    }

    *out = std::move(all);
    return true;
}

Json HelperWire::network(const BootNetwork& n)
{
    Json o = Json::Object();
    return o.set("protocol", kProtocol).set("network", n.toJson());
}

bool HelperWire::readNetwork(const Json& answer, BootNetwork* out, std::string* why)
{
    if (!answer.isObject() || !answer["protocol"].isNumber())
    {
        return refuse(why, "the boot helper's answer makes no sense");
    }

    if (answer["protocol"].integer().value_or(0) != kProtocol)
    {
        return refuse(why,
                      "the boot helper is of another version: install it again (sudo updraft-boot-helper install)");
    }

    return BootNetwork::read(answer["network"], "the boot helper's ", out, why);
}

Json HelperWire::lease(const DhcpLease& l)
{
    Json o = Json::Object();
    return o.set("mac", l.mac).set("address", l.address);
}

std::optional<DhcpLease> HelperWire::readLease(const Json& params)
{
    if (!params["mac"].isString() || !params["address"].isString())
    {
        return std::nullopt;
    }

    DhcpLease l
    {
        params["mac"].asString(),
        params["address"].asString(),
        {}
    };

    if (!base::NetNames::mac(l.mac) || !Ipv4::parse(l.address))
    {
        return std::nullopt;
    }

    return l;
}

} // namespace updraft::boot_net
