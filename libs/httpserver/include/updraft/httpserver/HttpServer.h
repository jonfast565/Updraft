#pragma once
#include "updraft/httpserver/Export.h"
#include "updraft/base/Json.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::http {

// The query of a request target ("a=1&b=x%20y"). Names and values are percent-decoded; '+' is kept as '+'.
class UPDRAFT_HTTPSERVER_EXPORT Query {
public:
    static Query parse(std::string_view raw);
    std::string value(std::string_view name) const;   // the first item with that name, "" when absent
    bool has(std::string_view name) const;

private:
    std::vector<std::pair<std::string, std::string>> m_items;
};

struct UPDRAFT_HTTPSERVER_EXPORT Request {
    std::string method;
    std::string path;                            // percent-decoded, without the query
    Query query;
    std::map<std::string, std::string> headers;  // lower-case names
    std::string body;

    std::string header(const std::string &name) const;   // "" when absent
};

using Headers = std::vector<std::pair<std::string, std::string>>;

// The answer side of one request. A handler answers now or keeps the responder and answers later; once the client
// has gone, answering does nothing. Handlers never see the connection itself.
class UPDRAFT_HTTPSERVER_EXPORT Responder {
public:
    struct Connection;
    explicit Responder(std::shared_ptr<Connection> c);
    ~Responder();
    Responder(const Responder &) = delete;
    Responder &operator=(const Responder &) = delete;

    void send(int status, std::string_view body, const Headers &headers = {});   // then closes the connection
    void sendJson(int status, const base::Json &body, Headers headers = {});
    void abort();                       // drop the connection without an answer
    bool connected() const;             // the client is still there and nothing was sent yet

private:
    std::shared_ptr<Connection> m_c;
    bool m_answered = false;
};
using ResponderPtr = std::shared_ptr<Responder>;

// One request per connection ("Connection: close"), which is all an installer, an agent or an admin tool needs.
// Requests larger than maxRequest bytes are answered 413 and never reach the handler.
class UPDRAFT_HTTPSERVER_EXPORT HttpServer {
public:
    struct Options {
        std::string bindAddress = "127.0.0.1";
        std::uint16_t port = 0;               // 0 = any free port
        std::string tlsCert, tlsKey;          // PEM files: serve HTTPS
        std::size_t maxRequest = 64 * 1024;
    };
    // The handler answers through the responder (now or later; it may also abort it).
    using Handler = std::function<void(const ResponderPtr &, const Request &)>;

    HttpServer(Options o, Handler h);
    ~HttpServer();
    HttpServer(const HttpServer &) = delete;
    HttpServer &operator=(const HttpServer &) = delete;
    bool start(std::string *err);
    std::uint16_t port() const;
    std::string scheme() const { return m_opt.tlsCert.empty() ? "http" : "https"; }

    static std::string reasonPhrase(int status);
    static std::optional<base::Json> parseObject(std::string_view body);
    // "Authorization: Bearer <token>", compared in constant time. An empty token never matches.
    static bool bearerMatches(const Request &r, std::string_view token);

private:
    struct Impl;
    Options m_opt;
    Handler m_handler;
    std::unique_ptr<Impl> m;
};

} // namespace updraft::http
