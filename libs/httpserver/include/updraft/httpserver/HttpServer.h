// +--------------------------------------------------------------------------------------------------+
// | File:        HttpServer.h                                                                        |
// | Description: One request per connection ("Connection: close"), which is all an installer or an   |
// |              admin tool needs.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/httpserver/Export.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/Responder.h"
#include "updraft/httpserver/TrustedProxies.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::http
{

class Transport;
using ResponderPtr = std::shared_ptr<Responder>;

// One request per connection ("Connection: close"), which is all an installer or an admin tool needs. A client that
// says
// "Connection: keep-alive" gets the connection left open for its next request, and the next.
// Requests larger than maxRequest bytes are answered 413 and never reach the handler.
//
// By default it runs on Boost.Asio with two threads of its own: one for the connections, one for the handlers, which
// are called one at a time. So a slow handler holds up other requests and no stream or WebSocket. Options::transport
// swaps the whole transport, for instance for Qt's (libs/httpserver_qt), which calls handlers on the thread that called
// start().
class UPDRAFT_HTTPSERVER_EXPORT HttpServer
{
public:
    struct Options
    {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0; // 0 = any free port
                                // PEM files: serve HTTPS
        std::string tlsCert;
        std::string tlsKey;
        std::size_t maxRequest = 64 * 1024;
        TrustedProxies proxies{};       // nobody: X-Forwarded-For is ignored, as anyone can write it
        std::size_t maxConnections = 0; // 0 = what the system's limit on open files leaves room for
        std::size_t maxUnasked =
            128; // connections of one network that have not sent their request yet; not for a trusted proxy
        std::chrono::seconds stalled{ 60 }; // so long may a client take nothing of an answer
        std::chrono::seconds unused{ 60 };  // so long is a connection kept for the next request; 0 = not at all
        std::function<std::unique_ptr<Transport>(const Options&,
                                                 const std::function<void(const ResponderPtr&, const Request&)>&)>
            transport; // empty = Asio (+ OpenSSL)
    };

    // The handler answers through the responder (now or later; it may also abort it).
    using Handler = std::function<void(const ResponderPtr&, const Request&)>;
    using TransportFactory = decltype(Options::transport);

    HttpServer(Options o, Handler h);
    ~HttpServer();
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    bool start(std::string* err);
    std::uint16_t port() const;

    std::string scheme() const { return m_opt.tlsCert.empty() ? "http" : "https"; }

    static std::string reasonPhrase(int status);
    static std::optional<base::Json> parseObject(std::string_view body);
    // "Authorization: Bearer <token>", compared in constant time. An empty token never matches.
    static bool bearerMatches(const Request& r, std::string_view token);

private:
    struct Impl;
    Options m_opt;
    Handler m_handler;
    std::unique_ptr<Impl> m;
};

} // namespace updraft::http
