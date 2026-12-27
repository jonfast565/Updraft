#include "updraft/agent/NearbyConfig.h"

#include "updraft/base/Url.h"

#include <algorithm>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#endif

namespace updraft::agent
{

using base::Json;

namespace
{

class Address
{
public:
    // One numeric address: not a name, and not "every address of this machine".
    static bool single(const std::string& s)
    {
        in_addr four{};
        if (inet_pton(AF_INET, s.c_str(), &four) == 1)
        {
            return four.s_addr != 0;
        }

        in6_addr six{};

        if (inet_pton(AF_INET6, s.c_str(), &six) != 1)
        {
            return false;
        }

        const auto* b = reinterpret_cast<const unsigned char*>(&six);
        const bool any = std::all_of(b, b + 16,
                                     [](unsigned char c)
                                     {
                                         return c == 0;
                                     });
        const bool mappedAny = std::all_of(b, b + 10,
                                           [](unsigned char c)
                                           {
                                               return c == 0;
                                           }) &&
                               b[10] == 0xff && b[11] == 0xff &&
                               std::all_of(b + 12, b + 16,
                                           [](unsigned char c)
                                           {
                                               return c == 0;
                                           });
        return !any && !mappedAny;
    }
};

bool onlyKeys(const Json& o, std::initializer_list<std::string_view> keys, const std::string& where, std::string* why)
{
    if (!o.isObject())
    {
        *why = where + " must be an object";
        return false;
    }

    for (const auto& [k, v] : o.object())
    {
        if (std::find(keys.begin(), keys.end(), k) == keys.end())
        {
            *why = where + ": unknown key '" + k + "'";
            return false;
        }
    }

    return true;
}

} // namespace

bool NearbyConfig::readServe(const Json& o, NearbyConfig* out, std::string* why)
{
    if (!onlyKeys(o, { "enabled", "bind", "port" }, "nearby.serve", why))
    {
        return false;
    }

    if (!o["enabled"].isBool())
    {
        *why = "nearby.serve.enabled must be true or false";
        return false;
    }

    out->serve = o["enabled"].asBool();
    out->bind = o["bind"].asString();

    if ((out->serve || o.contains("bind")) && !Address::single(out->bind))
    {
        *why = "nearby.serve.bind must be one IP address of this machine";
        return false;
    }

    if (!o.contains("port"))
    {
        return true;
    }

    const auto port = o["port"].integer();

    if (!port || *port < 1 || *port > 65535)
    {
        *why = "nearby.serve.port must be 1 to 65535";
        return false;
    }

    out->port = std::uint16_t(*port);
    return true;
}

bool NearbyConfig::readPeer(const Json& v, NearbyConfig* out, std::string* why)
{
    const auto u = base::Url::parse(v.asString());

    const bool plain = u && (u->scheme() == "http" || u->scheme() == "https") && !u->host().empty() &&
                       u->userInfo().empty() && (u->path().empty() || u->path() == "/") && !u->hasQuery() &&
                       !u->hasFragment() && u->port() != 0;
    if (!plain)
    {
        *why = "nearby.from must be addresses like http://10.0.0.5:8071";
        return false;
    }

    std::string peer = u->toString();

    if (peer.ends_with('/'))
    {
        peer.pop_back();
    }

    if (std::find(out->from.begin(), out->from.end(), peer) == out->from.end())
    {
        out->from.push_back(std::move(peer));
    }

    return true;
}

bool NearbyConfig::read(const Json& o, NearbyConfig* out, std::string* why)
{
    if (!onlyKeys(o, { "serve", "from" }, "nearby", why))
    {
        return false;
    }

    if (o.contains("serve") && !readServe(o["serve"], out, why))
    {
        return false;
    }

    if (!o.contains("from"))
    {
        return true;
    }

    if (!o["from"].isArray() || o["from"].size() > kMaxPeers)
    {
        *why = "nearby.from must be a list of at most " + std::to_string(kMaxPeers) + " addresses";
        return false;
    }

    return std::all_of(o["from"].array().begin(), o["from"].array().end(),
                       [&](const Json& v)
                       {
                           return readPeer(v, out, why);
                       });
}

} // namespace updraft::agent
