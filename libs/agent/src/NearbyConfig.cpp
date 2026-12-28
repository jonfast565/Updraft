#include "updraft/agent/NearbyConfig.h"

#include "Address.h"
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

bool NearbyConfig::onlyKeys(const Json& o, std::initializer_list<std::string_view> keys, const std::string& where,
                            std::string* why)
{
    if (!o.isObject())
    {
        *why = where + " must be an object";

        return false;
    }

    for (const auto& [k, v] : o.object())
    {
        if (std::ranges::find(keys, k) == keys.end())
        {
            *why = where + ": unknown key '" + k + "'";

            return false;
        }
    }

    return true;
}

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
    const auto url = base::Url::parse(v.asString());

    const bool plain = url && (url->scheme() == "http" || url->scheme() == "https") && !url->host().empty() &&
                       url->userInfo().empty() && (url->path().empty() || url->path() == "/") && !url->hasQuery() &&
                       !url->hasFragment() && url->port() != 0;
    if (!plain)
    {
        *why = "nearby.from must be addresses like http://10.0.0.5:8071";

        return false;
    }

    std::string peer = url->toString();

    if (peer.ends_with('/'))
    {
        peer.pop_back();
    }

    if (std::ranges::find(out->from, peer) == out->from.end())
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

    const auto matches = [&](const Json& v)
    {
        return readPeer(v, out, why);
    };

    return std::all_of(o["from"].array().begin(), o["from"].array().end(), matches);
}

} // namespace updraft::agent
