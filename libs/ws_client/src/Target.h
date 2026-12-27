// +--------------------------------------------------------------------------------------------------+
// | File:        Target.h                                                                            |
// | Description: Where a WebSocket client connects to: TLS or not, host, port, path and Host header. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ws_client/Client.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <optional>

namespace updraft::ws
{

struct Target
{
    bool tls = false;
    std::string host;
    std::string port;
    std::string path;
    std::string hostHeader;

    static std::optional<Target> of(const Client::Options& o);
};

} // namespace updraft::ws
