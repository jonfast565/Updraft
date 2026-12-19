#pragma once
#include "updraft/httpserver/HttpServer.h"

#include <string>

namespace updraft::http {

// Accepts connections and feeds their bytes to an Intake; one per HttpServer.
class Transport {
public:
    virtual ~Transport() = default;
    virtual bool start(std::string *err) = 0;
    virtual std::uint16_t port() const = 0;
};

// One connection's request so far. It answers 400/413 itself and calls the handler once with a complete request;
// bytes after that are ignored.
class Intake {
public:
    Intake(const HttpServer::Options &o, const HttpServer::Handler &h, ResponderPtr r) : m_opt(o), m_handler(h), m_responder(std::move(r)) {}
    void feed(const char *data, std::size_t size);
    bool done() const { return m_done; }

private:
    void refuse(int status, const char *message);

    const HttpServer::Options &m_opt;
    const HttpServer::Handler &m_handler;
    ResponderPtr m_responder;
    std::string m_buf;
    bool m_done = false;
};

class QtTransport {
public:
    static std::unique_ptr<Transport> make(const HttpServer::Options &o, const HttpServer::Handler &h);
};

class StdTransport {
public:
    static std::unique_ptr<Transport> make(const HttpServer::Options &o, const HttpServer::Handler &h);
};

} // namespace updraft::http
