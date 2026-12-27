#include "Target.h"

#include "updraft/base/Url.h"
#include "updraft/ws_client/Client.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::ws
{

std::optional<Target> Target::of(const Client::Options& o)
{
    const auto u = base::Url::parse(o.url);

    if (!u)
    {
        return std::nullopt;
    }

    const std::string scheme = u->scheme();
    const bool secure = scheme == "wss" || scheme == "https";

    if (!secure && scheme != "ws" && scheme != "http")
    {
        return std::nullopt;
    }

    Target t;
    t.tls = secure;
    t.host = u->host();
    t.port = std::to_string(u->port() > 0 ? u->port() : t.tls ? 443 : 80);
    t.hostHeader = t.host + ":" + t.port;

    if (t.host.size() > 2 && t.host.front() == '[')
    {
        t.host = t.host.substr(1, t.host.size() - 2);
    }

    t.path = u->path().empty() ? "/" : u->path();
    return t;
}

} // namespace updraft::ws
