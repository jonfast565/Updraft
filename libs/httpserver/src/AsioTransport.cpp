#include "AsioTransport.h"

#include "AsioServer.h"
#include "Socket.h"
#include "updraft/tls_openssl/OpenSsl.h"

#ifdef _MSC_VER
#pragma warning(disable : 4702) // unreachable code in the templates of Beast
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::http
{

std::unique_ptr<Transport> AsioTransport::make(const HttpServer::Options& o, const HttpServer::Handler& h)
{
    return std::make_unique<AsioServer>(o, h);
}

} // namespace updraft::http
