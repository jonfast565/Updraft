#pragma once
#include "updraft/httpserver/HttpServer.h"

#include <string>

namespace updraft::http {

// What accepts connections for an HttpServer and feeds their bytes to an Intake. The default is the std socket
// transport (plain, or TLS through libs/tls); libs/httpserver_qt adapts Qt's QTcpServer / QSslServer.
class UPDRAFT_HTTPSERVER_EXPORT Transport {
public:
    virtual ~Transport() = default;
    virtual bool start(std::string *err) = 0;
    virtual std::uint16_t port() const = 0;
};

// One connection's request so far, whichever transport carries it. It answers 400/413 itself and calls the handler
// once with a complete request; bytes after that are ignored.
class UPDRAFT_HTTPSERVER_EXPORT Intake {
public:
    Intake(const HttpServer::Options &o, const HttpServer::Handler &h, ResponderPtr r, Peer peer = {})
        : m_opt(o), m_handler(h), m_responder(std::move(r)), m_peer(std::move(peer)) {}
    void feed(const char *data, std::size_t size);
    bool done() const { return m_done; }

private:
    void refuse(int status, const char *message);

    const HttpServer::Options &m_opt;
    const HttpServer::Handler &m_handler;
    ResponderPtr m_responder;
    Peer m_peer;
    std::string m_buf;
    bool m_done = false;
};

} // namespace updraft::http
