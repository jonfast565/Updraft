#include "updraft/httpserver_qt/QtTransport.h"

#include "QtServer.h"
#include "updraft/httpserver/Transport.h"

namespace updraft::http
{

HttpServer::TransportFactory QtTransport::factory()
{
    return [](const HttpServer::Options& o, const HttpServer::Handler& h) -> std::unique_ptr<Transport>
    {
        return std::make_unique<QtServer>(o, h);
    };
}

} // namespace updraft::http
