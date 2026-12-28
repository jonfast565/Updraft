#include "updraft/desk_relay/RelayServer.h"

#include "updraft/desk_relay/Relay.h"

#include <cstdlib>

namespace updraft::desk_relay
{

bool RelayServer::start(std::string* err)
{
    if (m_opt.agentKey.empty() || m_opt.viewerKey.empty())
    {
        *err = "the relay needs a key for each side";

        return false;
    }

    http::HttpServer::Options options;
    options.bindAddress = m_opt.bindAddress;
    options.port = m_opt.port;
    options.tlsCert = m_opt.tlsCert;
    options.tlsKey = m_opt.tlsKey;
    options.maxRequest = live::Parcel::kMaxText + 16 * 1024;

    if (!Relay::mayListen(options, err))
    {
        return false;
    }

    auto onRequest = [&relay = m_relay](const http::ResponderPtr& s, const http::Request& r)
    {
        relay.serve(s, r);
    };

    m_http = std::make_unique<http::HttpServer>(options, std::move(onRequest));

    if (m_http->start(err))
    {
        return true;
    }

    *err = "the desktop relay: " + *err;

    m_http.reset();
    return false;
}

} // namespace updraft::desk_relay
