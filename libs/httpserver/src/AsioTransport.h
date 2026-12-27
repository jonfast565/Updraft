// +--------------------------------------------------------------------------------------------------+
// | File:        AsioTransport.h                                                                     |
// | Description: Makes the Asio transport of the HTTP server.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Transport.h"

namespace updraft::http
{

class AsioTransport
{
public:
    static std::unique_ptr<Transport> make(const HttpServer::Options& o, const HttpServer::Handler& h);
};

} // namespace updraft::http
