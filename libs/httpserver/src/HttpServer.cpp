#include "updraft/httpserver/HttpServer.h"

#include "AsioTransport.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/Transport.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <cctype>
#include <cstdint>

namespace updraft::http
{

struct HttpServer::Impl
{
    std::unique_ptr<Transport> transport;
};

HttpServer::HttpServer(Options o, Handler h)
    : m_opt(std::move(o)),
      m_handler(std::move(h)),
      m(std::make_unique<Impl>())
{}

HttpServer::~HttpServer() = default; // the transport stops (and joins its thread) before the handler goes

std::uint16_t HttpServer::port() const
{
    return m->transport ? m->transport->port() : 0;
}

bool HttpServer::start(std::string* err)
{
    m->transport = m_opt.transport ? m_opt.transport(m_opt, m_handler) : AsioTransport::make(m_opt, m_handler);

    if (m->transport->start(err))
    {
        return true;
    }

    m->transport.reset();
    return false;
}

std::string HttpServer::reasonPhrase(int status)
{
    switch (status)
    {
    case 200:
        return "OK";
    case 201:
        return "Created";
    case 202:
        return "Accepted";
    case 303:
        return "See Other";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 409:
        return "Conflict";
    case 406:
        return "Not Acceptable";
    case 426:
        return "Upgrade Required";
    case 413:
        return "Payload Too Large";
    case 421:
        return "Misdirected Request";
    case 429:
        return "Too Many Requests";
    case 503:
        return "Service Unavailable";
    default:
        return status >= 500 ? "Internal Server Error" : "Error";
    }
}

std::optional<base::Json> HttpServer::parseObject(std::string_view body)
{
    auto parsed = base::Json::parse(body);

    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    return parsed;
}

bool HttpServer::bearerMatches(const Request& r, std::string_view token)
{
    if (token.empty())
    {
        return false;
    }

    const std::string want = "Bearer " + std::string(token);
    const std::string got = r.header("authorization");

    if (want.size() != got.size())
    {
        return false;
    }

    unsigned char diff = 0;

    for (std::size_t i = 0; i < want.size(); ++i)
    {
        diff |= static_cast<unsigned char>(want[i] ^ got[i]);
    }

    return diff == 0;
}

} // namespace updraft::http
