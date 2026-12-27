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
    const auto url = base::Url::parse(o.url);

    if (!url)
    {
        return std::nullopt;
    }

    const std::string scheme = url->scheme();
    const bool secure = scheme == "wss" || scheme == "https";

    if (!secure && scheme != "ws" && scheme != "http")
    {
        return std::nullopt;
    }

    Target target;
    target.tls = secure;
    target.host = url->host();
    target.port = std::to_string(url->port() > 0 ? url->port() : target.tls ? 443 : 80);
    target.hostHeader = target.host + ":" + target.port;

    if (target.host.size() > 2 && target.host.front() == '[')
    {
        target.host = target.host.substr(1, target.host.size() - 2);
    }

    target.path = url->path().empty() ? "/" : url->path();
    return target;
}

} // namespace updraft::ws
